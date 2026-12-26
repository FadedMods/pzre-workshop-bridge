#include "lua_text_files.hpp"
#include "lua_array_list.hpp"
#include "runtime.hpp"
#include "lauxlib.h"
#include "lua.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <io.h>
#include <map>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace pzre {
namespace {
namespace fs = std::filesystem;

constexpr const char* readerType = "pzre.TextReader";
constexpr const char* writerType = "pzre.TextWriter";
constexpr const char* gameFileType = "pzre.GameFile";
constexpr const char* storageType = "pzre.ModStorage";
constexpr const char* storagePolicyType = "pzre.ModStoragePolicy";

struct GameFileEntry {
    const char* name;
    const char* fileName;
};

constexpr GameFileEntry gameFiles[] = {
    {"CHEAT_PANEL", "CheatPanel.ini"},
    {"EMOTES", "emote.ini"},
    {"ENTITY_LAYOUT", "entityLayout.ini"},
    {"FORAGE_MISSING_ITEMS_LOG", "forageMissingItems.log"},
    {"HOST", "host.ini"},
    {"INVITED", "invited.ini"},
    {"KEYS", "keys.ini"},
    {"KEYS_B42", "keysB42.ini"},
    {"LAYOUT", "layout.ini"},
    {"LUA_GLOBALS_LOG", "LuaGlobals.log"},
    {"MOD_LIST_SETTINGS", "pz_modlist_settings.cfg"},
    {"MOD_OPTIONS", "ModOptions.ini"},
    {"SAVED_BUILDS", "saved_builds.txt"},
    {"SAVED_OUTFITS", "saved_outfits.txt"},
    {"STATISTICS_DEBUG_LOG", "statisticsDebug.log"},
};

struct TextFile {
    std::FILE* stream = nullptr;
    static constexpr size_t block = 8192;
    size_t pos = 0, end = 0;
    bool skipLF = false;
    // Readers own one trailing block, charged to the Lua allocator.
    char* data() { return reinterpret_cast<char*>(this + 1); }
    bool available() {
        if (!stream) return false;
        if (pos == end) {
            pos = 0;
            end = std::fread(data(), 1, block, stream);
        }
        return end != 0;
    }
    fs::path destination;
    fs::path temporary;
    bool failed = false;

    ~TextFile()
    {
        if (stream)
            std::fclose(stream);
        if (!temporary.empty())
            DeleteFileW(temporary.c_str());
    }
};

bool missingPath()
{
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool cacheDirectory(const fs::path& path, bool create)
{
    if (create && !CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return !create && missingPath();
    return (attrs & FILE_ATTRIBUTE_DIRECTORY) && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

using AbsentFolders = std::set<fs::path>;

fs::path cachePath(const fs::path& root, std::string_view name, bool create, bool directories = false,
    AbsentFolders* absent = nullptr)
{
    if (name.empty() || name.find_first_of("<>:\"|?*") != std::string_view::npos)
        return {};
    for (const unsigned char c : name) {
        if (c < 32)
            return {};
    }
    const auto relative = fs::u8path(name);
    if (relative.has_root_path() || !relative.has_filename())
        return {};
    for (const auto& part : relative) {
        const wchar_t last = part.native().back();
        if (last == L'.' || last == L' ')
            return {};
    }
    // Compatibility checks often probe the same missing mod directories
    // for every script and overload. Only bundled, read-only layers use
    // this cache. Recheck all path components on successful reads.
    const auto parentKey = absent ? root / relative.parent_path() : fs::path{};
    if (absent && absent->count(parentKey)) return {};
    const auto available = [&](const fs::path& dir) {
        if (!absent) return cacheDirectory(dir, create);
        const DWORD attrs = GetFileAttributesW(dir.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES)
            return (attrs & FILE_ATTRIBUTE_DIRECTORY) && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
        if (missingPath() && absent->size() < 64 && parentKey.native().size() <= 512)
            absent->insert(parentKey);
        return false;
    };
    if (!available(root))
        return {};
    auto parent = root;
    for (const auto& part : relative.parent_path()) {
        parent /= part;
        if (!available(parent))
            return {};
    }
    const auto path = parent / relative.filename();
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (absent && attrs == INVALID_FILE_ATTRIBUTES) return {};
    if (attrs != INVALID_FILE_ATTRIBUTES && ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (!directories && (attrs & FILE_ATTRIBUTE_DIRECTORY))))
        return {};
    return path;
}

std::FILE* openDiskStream(const fs::path& path, DWORD access, DWORD disposition)
{
    const bool reading = access == GENERIC_READ;
    const DWORD sharing = reading ? FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE : FILE_SHARE_READ;
    const HANDLE handle = CreateFileW(path.c_str(), access, sharing, nullptr, disposition,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return nullptr;
    BY_HANDLE_FILE_INFORMATION details{};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &details) ||
        (details.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        details.nNumberOfLinks != 1) {
        CloseHandle(handle);
        return nullptr;
    }
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_BINARY | (reading ? _O_RDONLY : _O_WRONLY));
    if (fd < 0) {
        CloseHandle(handle);
        return nullptr;
    }
    auto* stream = _fdopen(fd, reading ? "rb" : "wb");
    if (!stream)
        _close(fd);
    return stream;
}

fs::path pendingPath(const fs::path& destination)
{
    static std::atomic<unsigned> sequence{0};
    return destination.parent_path() / (L".bridge-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
        std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(sequence.fetch_add(1)) + L".tmp");
}

TextFile& checkedFile(lua_State* l, const char* type)
{
    return *static_cast<TextFile*>(luaL_checkudata(l, 1, type));
}

template <typename T>
int destroyResource(lua_State* l)
{
    static_cast<T*>(lua_touserdata(l, 1))->~T();
    return 0;
}

template <bool Writing>
int closeFile(lua_State* l)
{
    auto& file = checkedFile(l, Writing ? writerType : readerType);
    if (!file.stream)
        return 0;
    const bool ready = !file.failed && (file.temporary.empty() ||
        (std::fflush(file.stream) == 0 && _commit(_fileno(file.stream)) == 0));
    const bool closed = std::fclose(file.stream) == 0;
    file.stream = nullptr;
    if (!file.temporary.empty() && ready && closed && MoveFileExW(file.temporary.c_str(), file.destination.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        file.temporary.clear();
    }
    if (!ready || !closed || !file.temporary.empty()) {
        if (!file.temporary.empty() && DeleteFileW(file.temporary.c_str()))
            file.temporary.clear();
        return luaL_error(l, "could not close the Workshop Lua text file");
    }
    return 0;
}

static bool pushTextLine(lua_State* l, TextFile& file)
{
    if (file.skipLF && file.available() && file.data()[file.pos] == '\n')
        ++file.pos;
    file.skipLF = false;
    if (!file.available()) return false;
    // Push short lines directly. Only assemble lines spanning multiple reads.
    luaL_Buffer line;
    bool partial = false;
    do {
        const char* start = file.data() + file.pos;
        const size_t size = file.end - file.pos;
        const auto* lf = static_cast<const char*>(std::memchr(start, '\n', size));
        const auto* cr = static_cast<const char*>(std::memchr(start, '\r', lf ? lf - start : size));
        if (const auto* stop = cr ? cr : lf) {
            file.pos += stop - start + 1;
            file.skipLF = cr != nullptr;
            if (!partial) {
                lua_pushlstring(l, start, stop - start);
                return true;
            }
            luaL_addlstring(&line, start, stop - start);
            break;
        }
        if (!partial) luaL_buffinit(l, &line);
        partial = true;
        luaL_addlstring(&line, start, size);
        file.pos = file.end;
    } while (file.available());
    luaL_pushresult(&line);
    return true;
}

int readLine(lua_State* l)
{
    if (!pushTextLine(l, checkedFile(l, readerType)))
        lua_pushnil(l);
    return 1;
}

template <bool NewLine>
int writeText(lua_State* l)
{
    auto& file = checkedFile(l, writerType);
    size_t size = 0;
    const char* value = luaL_checklstring(l, 2, &size);
    if (!file.stream)
        return luaL_error(l, "Workshop Lua text file is closed");
    if (std::fwrite(value, 1, size, file.stream) != size || (NewLine && std::fputs("\r\n", file.stream) == EOF)) {
        file.failed = true;
        return luaL_error(l, "could not write the Workshop Lua text file");
    }
    return 0;
}

const fs::path& textCache(lua_State* l)
{
    return *static_cast<const fs::path*>(lua_touserdata(l, lua_upvalueindex(1)));
}

template <bool Writing>
int openTextFileAt(lua_State* l, fs::path path, bool emptyReader = false, bool append = false)
{
    if (!path.empty()) {
        auto& file = *new (lua_newuserdatauv(l, sizeof(TextFile) + (Writing ? 0 : TextFile::block), 0)) TextFile;
        luaL_setmetatable(l, Writing ? writerType : readerType);
        if (!Writing) {
            file.stream = openDiskStream(path, GENERIC_READ, OPEN_EXISTING);
            if (file.stream || emptyReader)
                return 1;
        } else if (append) {
            file.stream = openDiskStream(path, FILE_APPEND_DATA, OPEN_ALWAYS);
        } else {
            auto temporary = pendingPath(path);
            file.stream = openDiskStream(temporary, GENERIC_WRITE, CREATE_NEW);
            if (file.stream) {
                file.destination = std::move(path);
                file.temporary = std::move(temporary);
            }
        }
        if (file.stream)
            return 1;
        lua_pop(l, 1);
    }
    lua_pushnil(l);
    return 1;
}

template <bool Writing>
int openTextFilePath(lua_State* l, std::string_view name, bool emptyReader = false, bool append = false)
{
    fs::path path;
    try {
        path = cachePath(textCache(l), name, Writing);
    } catch (const std::exception&) {
    }
    return openTextFileAt<Writing>(l, std::move(path), emptyReader, append);
}

template <bool Writing>
int openTextFile(lua_State* l)
{
    size_t size = 0;
    const char* name = luaL_checklstring(l, 1, &size);
    return openTextFilePath<Writing>(l, {name, size}, !Writing && lua_toboolean(l, 2), Writing && lua_toboolean(l, 3));
}

const GameFileEntry& checkedGameFile(lua_State* l)
{
    return **static_cast<const GameFileEntry**>(luaL_checkudata(l, 1, gameFileType));
}

// Project Zomboid's own copy of a GameFile, read only until the bridge writes its own.
fs::path gameFileFallback;

fs::path fallbackGameFile(const GameFileEntry& file)
{
    if (gameFileFallback.empty())
        return {};
    auto path = gameFileFallback / fs::u8path(file.fileName);
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ? path : fs::path{};
}

int gameFileLines(lua_State* l)
{
    const auto& file = checkedGameFile(l);
    openTextFilePath<false>(l, file.fileName);
    if (lua_isnil(l, -1)) {
        if (auto fallback = fallbackGameFile(file); !fallback.empty()) {
            lua_pop(l, 1);
            openTextFileAt<false>(l, std::move(fallback));
        }
    }
    auto* reader = static_cast<TextFile*>(luaL_testudata(l, -1, readerType));
    pushArrayList(l);
    if (reader) {
        const int list = lua_gettop(l);
        while (pushTextLine(l, *reader)) {
            appendArrayList(l, list, -1);
            lua_pop(l, 1);
        }
        std::fclose(reader->stream);
        reader->stream = nullptr;
    }
    return 1;
}

int gameFileWriter(lua_State* l)
{
    return openTextFilePath<true>(l, checkedGameFile(l).fileName);
}

int gameFileExists(lua_State* l)
{
    const auto& file = checkedGameFile(l);
    bool exists = false;
    try {
        const auto path = cachePath(textCache(l), file.fileName, false);
        exists = !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        exists = exists || !fallbackGameFile(file).empty();
    } catch (const std::exception&) {
    }
    lua_pushboolean(l, exists);
    return 1;
}

std::string lowerAscii(std::string_view value)
{
    std::string result(value);
    for (char& ch : result) {
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch + 'a' - 'A');
    }
    return result;
}

bool reservedFileName(std::string_view segment)
{
    auto stem = segment.substr(0, segment.find('.'));
    const auto last = stem.find_last_not_of(' ');
    stem = stem.substr(0, last == std::string_view::npos ? 0 : last + 1);
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "clock$" ||
        stem == "conin$" || stem == "conout$")
        return true;
    if (stem.substr(0, 3) != "com" && stem.substr(0, 3) != "lpt")
        return false;
    const auto number = stem.substr(3);
    return (number.size() == 1 && number[0] >= '1' && number[0] <= '9') ||
        number == "¹" || number == "²" || number == "³";
}

bool validModId(std::string_view id)
{
    return !id.empty() && id.front() != ' ' && id.back() != ' ' &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-.") == std::string_view::npos &&
        id.find("..") == std::string_view::npos && id.back() != '.' && !reservedFileName(lowerAscii(id));
}

std::string storageName(lua_State* l, bool listing = false)
{
    constexpr std::string_view forbidden[] = {"exe", "com", "bat", "cmd", "msi", "scr", "pif", "lnk", "reg",
        "dll", "ps1", "vbs", "vbe", "js", "jse", "wsf", "wsh", "jar", "sh", "command", "app", "dylib", "so"};
    size_t length = 0;
    const char* value = luaL_checklstring(l, 2, &length);
    std::string path(value, length);
    if (listing && path == ".")
        return path;
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty() || path.front() == '/' || path.back() == '/' || path.find("..") != std::string::npos ||
        path.find_first_of("<>:\"|?*") != std::string::npos ||
        std::any_of(path.begin(), path.end(), [](unsigned char ch) { return ch < 32; }))
        luaL_argerror(l, 2, "invalid ModStorage file name");

    for (size_t start = 0; start < path.size();) {
        const auto slash = path.find('/', start);
        const auto segment = lowerAscii(std::string_view(path).substr(start, slash == std::string::npos ? slash : slash - start));
        const auto dot = segment.rfind('.');
        const auto extension = dot == std::string::npos ? std::string_view{} : std::string_view(segment).substr(dot + 1);
        if (segment.empty() || segment.back() == '.' || segment.back() == ' ' || reservedFileName(segment) ||
            std::find(std::begin(forbidden), std::end(forbidden), extension) != std::end(forbidden))
            luaL_argerror(l, 2, "forbidden ModStorage file name");
        if (slash == std::string::npos)
            break;
        start = slash + 1;
    }
    return path;
}

struct StoragePolicy {
    fs::path root;
    fs::path legacy;
    std::map<std::string, std::string, std::less<>> owners;
    std::map<std::string, std::string, std::less<>> aliases;
};

struct ModStorage {
    fs::path parent;
    std::vector<fs::path> roots;
};

bool supportsModStorage(std::string_view version)
{
    constexpr std::string_view prefix = "42.";
    if (version.substr(0, prefix.size()) != prefix)
        return false;
    unsigned minor = 0;
    const auto result = std::from_chars(version.data() + prefix.size(), version.data() + version.size(), minor);
    return result.ec == std::errc{} && minor >= 23;
}

int getModStorage(lua_State* l)
{
    const auto& policy = *static_cast<const StoragePolicy*>(lua_touserdata(l, lua_upvalueindex(1)));
    const bool hasId = lua_gettop(l) != 0;
    std::string_view requested;
    if (hasId) {
        size_t size = 0;
        const auto* value = luaL_checklstring(l, 1, &size);
        requested = {value, size};
        if (const auto alias = policy.aliases.find(requested); alias != policy.aliases.end())
            requested = alias->second;
    }
    for (int level = 1; ; ++level) {
        lua_Debug frame{};
        if (!lua_getstack(l, level, &frame))
            break;
        if (!lua_getinfo(l, "S", &frame) || frame.srclen <= 1 || frame.source[0] != '@')
            continue;
        const auto found = policy.owners.find(std::string_view(frame.source + 1, frame.srclen - 1));
        if (found == policy.owners.end() || (hasId && found->second != requested))
            continue;
        const auto& owner = found->second;
        auto& storage = *new (lua_newuserdatauv(l, sizeof(ModStorage), 0)) ModStorage;
        luaL_setmetatable(l, storageType);
        storage.parent = policy.root;
        storage.roots.push_back(policy.root / fs::u8path(lowerAscii(owner)));
        for (const auto& alias : policy.aliases) {
            if (alias.second == owner && lowerAscii(alias.first) != lowerAscii(owner))
                storage.roots.push_back(policy.root / fs::u8path(lowerAscii(alias.first)));
        }
        storage.roots.push_back(policy.legacy);
        return 1;
    }
    return luaL_error(l, hasId ? "requested ModStorage owner is outside the Lua call stack" :
        "no calling mod found for ModStorage");
}

const ModStorage& checkedStorage(lua_State* l)
{
    return *static_cast<const ModStorage*>(luaL_checkudata(l, 1, storageType));
}

fs::path findStorageFile(const ModStorage& storage, std::string_view name, bool directories = false)
{
    for (const auto& root : storage.roots) {
        if (root.parent_path() == storage.parent && !cacheDirectory(storage.parent, false))
            continue;
        auto path = cachePath(root, name, false, directories);
        if (!path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            return path;
    }
    return {};
}

template <bool Writing, bool Append = false>
int openStorageText(lua_State* l)
{
    const auto& storage = checkedStorage(l);
    const auto name = storageName(l);
    fs::path path;
    try {
        if constexpr (Writing) {
            if (cacheDirectory(storage.parent, true))
                path = cachePath(storage.roots.front(), name, true);
        } else {
            path = findStorageFile(storage, name);
        }
    } catch (const std::exception&) {
    }
    return openTextFileAt<Writing>(l, std::move(path), false, Append);
}

template <bool Delete>
int storageCheck(lua_State* l)
{
    const auto& storage = checkedStorage(l);
    const auto name = storageName(l);
    bool result = false;
    try {
        if constexpr (Delete) {
            if (cacheDirectory(storage.parent, false)) {
                const auto path = cachePath(storage.roots.front(), name, false, true);
                if (!path.empty()) {
                    const DWORD attributes = GetFileAttributesW(path.c_str());
                    result = attributes != INVALID_FILE_ATTRIBUTES && ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ?
                        RemoveDirectoryW(path.c_str()) != 0 : DeleteFileW(path.c_str()) != 0);
                }
            }
        } else {
            result = !findStorageFile(storage, name, true).empty();
        }
    } catch (const std::exception&) {
    }
    lua_pushboolean(l, result);
    return 1;
}

int listStorage(lua_State* l)
{
    const auto& storage = checkedStorage(l);
    const auto name = storageName(l, true);
    pushArrayList(l);
    const int list = lua_gettop(l);
    std::set<std::string> names;
    try {
        for (const auto& root : storage.roots) {
            if (root.parent_path() == storage.parent && !cacheDirectory(storage.parent, false))
                continue;
            const auto directory = name == "." ? root : cachePath(root, name, false, true);
            if (directory.empty() || !cacheDirectory(directory, false))
                continue;
            std::error_code error;
            for (fs::directory_iterator entry(directory, error), end; !error && entry != end; entry.increment(error)) {
                const auto attributes = GetFileAttributesW(entry->path().c_str());
                if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
                    continue;
                const auto file = entry->path().filename().u8string();
                if (names.insert(file).second) {
                    lua_pushlstring(l, file.data(), file.size());
                    appendArrayList(l, list, -1);
                    lua_pop(l, 1);
                }
            }
        }
    } catch (const std::exception&) {
    }
    return 1;
}

void exposeFileType(lua_State* l, const char* name, const luaL_Reg* methods)
{
    luaL_newmetatable(l, name);
    lua_pushcfunction(l, destroyResource<TextFile>);
    lua_setfield(l, -2, "__gc");
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
    lua_newtable(l);
    luaL_setfuncs(l, methods, 0);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);
}
}

void exposeLuaTextFiles(lua_State* l, const std::filesystem::path& cacheRoot, const std::filesystem::path& userLuaRoot)
{
    lua_pushcfunction(l, [](lua_State* state) {
        lua_pushliteral(state, "\\");
        return 1;
    });
    lua_setglobal(l, "getFileSeparator");
    gameFileFallback = userLuaRoot;
    const luaL_Reg reader[] = {{"readLine", readLine}, {"close", closeFile<false>}, {nullptr, nullptr}};
    const luaL_Reg writer[] = {{"write", writeText<false>}, {"writeln", writeText<true>},
        {"close", closeFile<true>}, {nullptr, nullptr}};
    exposeFileType(l, readerType, reader);
    exposeFileType(l, writerType, writer);
    lua_pushlightuserdata(l, const_cast<fs::path*>(&cacheRoot));
    lua_pushcclosure(l, openTextFile<false>, 1);
    lua_setglobal(l, "getFileReader");
    lua_pushlightuserdata(l, const_cast<fs::path*>(&cacheRoot));
    lua_pushcclosure(l, openTextFile<true>, 1);
    lua_setglobal(l, "getFileWriter");
    lua_pushlightuserdata(l, const_cast<fs::path*>(&cacheRoot));
    lua_pushcclosure(l, [](lua_State* state) {
        size_t size = 0;
        const char* name = luaL_optlstring(state, 1, "", &size);
        bool exists = false;
        if (size > 0) {
            try {
                const std::string_view sv(name, size);
                const auto path = cachePath(textCache(state), sv, false);
                if (!path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    exists = true;
                } else if (!gameFileFallback.empty()) {
                    const auto fb = cachePath(gameFileFallback, sv, false);
                    if (!fb.empty() && GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES)
                        exists = true;
                }
            } catch (const std::exception&) { }
        }
        lua_pushboolean(state, exists);
        return 1;
    }, 1);
    lua_setglobal(l, "fileExists");

    const luaL_Reg gameFileMethods[] = {{"lines", gameFileLines}, {"writer", gameFileWriter},
        {"exists", gameFileExists}, {nullptr, nullptr}};
    luaL_newmetatable(l, gameFileType);
    lua_pushliteral(l, "GameFile");
    lua_setfield(l, -2, "__metatable");
    lua_newtable(l);
    lua_pushlightuserdata(l, const_cast<fs::path*>(&cacheRoot));
    luaL_setfuncs(l, gameFileMethods, 1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    lua_newtable(l);
    for (const auto& entry : gameFiles) {
        *static_cast<const GameFileEntry**>(lua_newuserdatauv(l, sizeof(const GameFileEntry*), 0)) = &entry;
        luaL_setmetatable(l, gameFileType);
        lua_setfield(l, -2, entry.name);
    }
    lua_setglobal(l, "GameFile");
}

namespace {
std::string_view trimmed(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// key=value lines of a mod.info; the first value of each key, as ChooseGameInfo.readModInfo keeps it.
std::map<std::string, std::string> readModInfoFile(const fs::path& file)
{
    std::map<std::string, std::string> fields;
    std::ifstream stream(file, std::ios::binary);
    std::string line;
    while (std::getline(stream, line)) {
        const auto equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        const auto key = lowerAscii(trimmed(std::string_view(line).substr(0, equals)));
        if (!key.empty() && !fields.count(key))
            fields.emplace(key, std::string(trimmed(std::string_view(line).substr(equals + 1))));
    }
    return fields;
}

void pushConstant(lua_State* l, const char* method, const std::string* value)
{
    if (value)
        lua_pushlstring(l, value->data(), value->size());
    else
        lua_pushnil(l);
    lua_pushcclosure(l, [](lua_State* state) {
        lua_pushvalue(state, lua_upvalueindex(1));
        return 1;
    }, 1);
    lua_setfield(l, -2, method);
}

int modInfoByID(lua_State* l)
{
    const char* id = luaL_checkstring(l, 1);
    lua_getfield(l, lua_upvalueindex(1), id);
    return 1;
}

// Keep the authorized paths separate from the mod-info tables that scripts can edit.
struct ModFiles {
    fs::path root;
    fs::path version;
    AbsentFolders missing;
};
using ModFileIndex = std::map<std::string, ModFiles, std::less<>>;

int getModFileReader(lua_State* l)
{
    auto& files = *static_cast<ModFileIndex*>(lua_touserdata(l, lua_upvalueindex(1)));
    size_t idSize = 0, pathSize = 0;
    const auto* id = lua_tolstring(l, 1, &idSize);
    const auto* path = lua_tolstring(l, 2, &pathSize);
    if (!id || !path || !pathSize) {
        lua_pushnil(l);
        return 1;
    }
    const std::string_view requested(id, idSize);
    auto mod = files.find(requested);
    // A number of mods use their lower-case storage id for bundled reads.
    // Exact ids win. Never guess between two active ids that differ only in case.
    if (mod == files.end()) {
        const auto folded = lowerAscii(requested);
        for (auto it = files.begin(); it != files.end(); ++it) {
            if (lowerAscii(it->first) != folded)
                continue;
            if (mod != files.end()) {
                lua_pushnil(l);
                return 1;
            }
            mod = it;
        }
    }
    // Both Build 42.23 overloads are read-only, including the legacy three-argument form.
    if (mod != files.end()) {
        try {
            auto& entry = mod->second;
            const std::string_view name(path, pathSize);
            const auto relative = fs::u8path(name);
            for (const auto& part : relative)
                if (reservedFileName(lowerAscii(part.u8string()))) {
                    lua_pushnil(l);
                    return 1;
                }
            if (cacheDirectory(entry.root, false)) {
                for (const auto& layer : {entry.version, entry.root / L"common"}) {
                    if (layer.empty())
                        continue;
                    auto file = cachePath(layer, name, false, false, &entry.missing);
                    if (file.empty())
                        continue;
                    openTextFileAt<false>(l, std::move(file));
                    if (!lua_isnil(l, -1))
                        return 1;
                    lua_pop(l, 1);
                }
            }
        } catch (const std::exception&) {
            // Invalid filesystem encodings and unavailable paths are missing resources.
        }
    }
    lua_pushnil(l);
    return 1;
}
}

void exposeModInfo(lua_State* l, const Config& config)
{
    luaL_newmetatable(l, "pzre.ModFileIndex");
    lua_pushcfunction(l, destroyResource<ModFileIndex>);
    lua_setfield(l, -2, "__gc");
    lua_pop(l, 1);
    auto& files = *new (lua_newuserdatauv(l, sizeof(ModFileIndex), 0)) ModFileIndex;
    luaL_setmetatable(l, "pzre.ModFileIndex");
    lua_newtable(l);
    for (const auto& [root, id] : config.modRoots) {
        // Older profiles only recorded media roots.
        fs::path versionDir;
        if (const auto selected = config.modVersions.find(id); selected != config.modVersions.end())
            versionDir = root / fs::u8path(selected->second);
        else {
            for (const auto& media : config.mediaRoots) {
                const auto dir = media.lexically_normal().parent_path();
                if (dir.parent_path() == root && lowerAscii(dir.filename().u8string()) != "common")
                    versionDir = dir;
            }
        }
        if (std::find(config.activeMods.begin(), config.activeMods.end(), id) != config.activeMods.end())
            files.emplace(id, ModFiles{root, versionDir, {}});
        std::error_code error;
        const auto info = !versionDir.empty() && fs::is_regular_file(versionDir / L"mod.info", error)
            ? versionDir / L"mod.info" : fs::is_regular_file(root / L"common" / L"mod.info", error)
            ? root / L"common" / L"mod.info" : root / L"mod.info";
        auto fields = readModInfoFile(info);
        const auto field = [&fields](const char* key) -> const std::string* {
            const auto found = fields.find(key);
            return found == fields.end() ? nullptr : &found->second;
        };
        // Steam Workshop items sit in content\108600\<workshop id>\mods\<folder>.
        std::string workshop;
        const auto item = root.parent_path().parent_path();
        if (lowerAscii(root.parent_path().filename().u8string()) == "mods" && item.parent_path().filename() == L"108600")
            workshop = item.filename().u8string();
        const auto dir = root.u8string();
        const auto version = (versionDir.empty() ? root : versionDir).u8string();
        const auto common = (root / L"common").u8string();
        lua_newtable(l);
        pushConstant(l, "getId", &id);
        pushConstant(l, "getName", field("name") ? field("name") : &id);
        pushConstant(l, "getModVersion", field("modversion"));
        pushConstant(l, "getDescription", field("description"));
        pushConstant(l, "getAuthor", field("author"));
        pushConstant(l, "getUrl", field("url"));
        pushConstant(l, "getVersionMin", field("versionmin"));
        pushConstant(l, "getVersionMax", field("versionmax"));
        pushConstant(l, "getDir", &dir);
        pushConstant(l, "getVersionDir", &version);
        pushConstant(l, "getCommonDir", &common);
        pushConstant(l, "getWorkshopID", workshop.empty() ? nullptr : &workshop);
        lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
        lua_setfield(l, -2, "isAvailable");
        // getRequire: a fresh ArrayList of the required ids, as written in mod.info.
        lua_newtable(l);
        if (const auto* require = field("require")) {
            lua_Integer index = 1;
            std::string_view rest = *require;
            while (!rest.empty()) {
                const auto comma = rest.find(',');
                const auto entry = trimmed(rest.substr(0, comma));
                if (!entry.empty()) {
                    lua_pushlstring(l, entry.data(), entry.size());
                    lua_rawseti(l, -2, index++);
                }
                if (comma == std::string_view::npos)
                    break;
                rest.remove_prefix(comma + 1);
            }
        }
        lua_pushcclosure(l, [](lua_State* state) {
            pushArrayList(state);
            const int list = lua_gettop(state);
            const auto count = lua_rawlen(state, lua_upvalueindex(1));
            for (lua_Integer index = 1; index <= static_cast<lua_Integer>(count); ++index) {
                lua_rawgeti(state, lua_upvalueindex(1), index);
                appendArrayList(state, list, -1);
                lua_pop(state, 1);
            }
            return 1;
        }, 1);
        lua_setfield(l, -2, "getRequire");
        lua_setfield(l, -2, id.c_str());
    }
    lua_pushcclosure(l, modInfoByID, 1);
    lua_setglobal(l, "getModInfoByID");
    lua_pushcclosure(l, getModFileReader, 1);
    lua_setglobal(l, "getModFileReader");
}

void exposeLuaModStorage(lua_State* l, const fs::path& cacheRoot, const Config& config)
{
    if (!supportsModStorage(config.stockVersion) || config.modRoots.empty())
        return;
    luaL_newmetatable(l, storageType);
    lua_pushcfunction(l, destroyResource<ModStorage>);
    lua_setfield(l, -2, "__gc");
    lua_pushliteral(l, "ModStorage");
    lua_setfield(l, -2, "__metatable");
    const luaL_Reg methods[] = {{"writer", openStorageText<true>}, {"appender", openStorageText<true, true>},
        {"reader", openStorageText<false>}, {"exists", storageCheck<false>}, {"delete", storageCheck<true>},
        {"list", listStorage}, {nullptr, nullptr}};
    lua_newtable(l);
    luaL_setfuncs(l, methods, 0);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    luaL_newmetatable(l, storagePolicyType);
    lua_pushcfunction(l, destroyResource<StoragePolicy>);
    lua_setfield(l, -2, "__gc");
    lua_pop(l, 1);
    auto& policy = *new (lua_newuserdatauv(l, sizeof(StoragePolicy), 0)) StoragePolicy;
    luaL_setmetatable(l, storagePolicyType);
    policy.root = cacheRoot.parent_path() / L"mod_storage";
    policy.legacy = cacheRoot;
    std::set<std::string> active;
    for (const auto& id : config.activeMods)
        active.emplace(lowerAscii(id));
    for (const auto& alias : config.modStorageAliases) {
        if (validModId(alias.second) && !active.count(lowerAscii(alias.second)))
            policy.aliases.emplace(alias.second, alias.first);
    }
    for (const auto& source : config.lua) {
        auto parent = source.path.lexically_normal().parent_path();
        while (parent != parent.root_path() && !parent.empty()) {
            const auto root = config.modRoots.find(parent);
            if (root != config.modRoots.end()) {
                if (validModId(root->second) && std::find(config.activeMods.begin(), config.activeMods.end(), root->second) != config.activeMods.end())
                    policy.owners.emplace(source.path.u8string(), root->second);
                break;
            }
            parent = parent.parent_path();
        }
    }
    lua_pushcclosure(l, getModStorage, 1);
    lua_setglobal(l, "getModStorage");
}
}
