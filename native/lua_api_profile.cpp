// Diagnostic Lua profiler, off unless PZRE_WORKSHOP_LUA_API_PROFILE=1.
//
// A call/return hook times every C function (the bridge's Lua API, by the name the caller used) and every Lua
// function (by source and defining line), inclusive of callees. Every five seconds it logs the 40 entries with
// the most time and starts a new window. Mod Lua has no debug library or high-resolution clock, so slow mod
// frames are attributed here, inside the host.
#include "lua_api_profile.hpp"
#include "lua_stock_fallback.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lstate.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <windows.h>

namespace pzre {
namespace {
struct Frame {
    const CallInfo* call;
    std::string key;
    int64_t start;
};

struct Stat {
    uint64_t calls = 0;
    int64_t total = 0;
};

struct Profile {
    std::unordered_map<const lua_State*, std::vector<Frame>> stacks;
    std::unordered_map<std::string, Stat> stats;
    int64_t frequency = 0;
    int64_t windowStart = 0;
};

Profile* profile = nullptr;
lua_Hook budgetHook = nullptr;
// Optional, process-local evidence. Record each distinct caller and target on
// entry and normal return. Never log arguments, chat, or save data. A return
// from a compatibility stub is deliberately distinct from an implementation.
struct Site {
    const Instruction* pc;
    const TString* source;
    uintptr_t target;
    int event;
    bool operator==(const Site& other) const noexcept {
        return pc == other.pc && source == other.source && target == other.target && event == other.event;
    }
};
struct SiteHash {
    size_t operator()(const Site& s) const noexcept {
        return std::hash<const void*>{}(s.pc) ^ (s.target << 1) ^ s.event;
    }
};
FILE* trace = nullptr;
std::unordered_set<Site, SiteHash> observed;
constexpr size_t maxSites = 1500000;

void traceCall(lua_State* l, lua_Debug* ar)
{
    const auto* ci = ar->i_ci;
    const auto* parent = ci->previous;
    if (!parent || !isLua(parent) || observed.size() >= maxSites)
        return;
    const auto* source = clLvalue(s2v(parent->func.p))->p->source;
    if (!source || getstr(source)[0] != '@')
        return;
    const auto* fn = s2v(ci->func.p);
    const auto address = ttisLclosure(fn) ? reinterpret_cast<uintptr_t>(clLvalue(fn)->p) :
        ttislcf(fn) ? reinterpret_cast<uintptr_t>(fvalue(fn)) :
        ttisCclosure(fn) ? reinterpret_cast<uintptr_t>(clCvalue(fn)->f) : 0;
    if (!observed.insert({parent->u.l.savedpc, source, address, ar->event}).second)
        return;
    lua_Debug caller{};
    if (!lua_getstack(l, 1, &caller) || !lua_getinfo(l, "Sl", &caller) || caller.currentline < 1 ||
        !lua_getinfo(l, "Snf", ar))
        return;
    const bool stub = isStockFallbackStub(l, -1);
    lua_pop(l, 1);
    const auto field = [](const char* s) {
        return s && !std::strpbrk(s, "\t\r\n") ? s : "?";
    };
    const auto* kind = stub ? "fallback" : ar->what[0] == 'C' ? "native" : "lua";
    const auto* event = ar->event == LUA_HOOKRET ? "return" : ar->event == LUA_HOOKTAILCALL ? "tail" : "call";
    fprintf(trace, "%s\t%d\t%s\t%s\t%s\t%s\t%d\n", field(caller.source + 1), caller.currentline,
        event, kind, field(ar->name), ar->source && *ar->source == '@' ? field(ar->source + 1) : "-", ar->linedefined);
    if (observed.size() == maxSites)
        fputs("!truncated\n", trace);
    if ((observed.size() & 4095) == 0)
        fflush(trace);
}

int hookMask() noexcept
{
    return profile || trace ? LUA_MASKCALL | LUA_MASKRET : 0;
}
constexpr int64_t windowSeconds = 5;
constexpr size_t reportRows = 40;

int64_t now() noexcept
{
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return counter.QuadPart;
}

void close(Stat& stat, int64_t start, int64_t end) noexcept
{
    ++stat.calls;
    stat.total += end - start;
}

void report(int64_t end)
{
    auto& state = *profile;
    std::vector<std::pair<const std::string*, Stat>> rows;
    rows.reserve(state.stats.size());
    for (const auto& [key, stat] : state.stats)
        rows.emplace_back(&key, stat);
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.total > b.second.total; });
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(2);
    const double seconds = static_cast<double>(end - state.windowStart) / static_cast<double>(state.frequency);
    out << "window_s=" << seconds;
    for (size_t i = 0; i < std::min(reportRows, rows.size()); ++i) {
        const double ms = static_cast<double>(rows[i].second.total) * 1000.0 / static_cast<double>(state.frequency);
        out << " | " << *rows[i].first << " calls=" << rows[i].second.calls << " ms=" << ms;
    }
    log("Lua API profile", out.str().c_str());
    state.stats.clear();
    state.windowStart = end;
}

void hook(lua_State* l, lua_Debug* ar)
{
    if (ar->event == LUA_HOOKCOUNT) {
        if (budgetHook)
            budgetHook(l, ar);
        return;
    }
    if (trace)
        traceCall(l, ar);
    if (!profile)
        return;
    const auto time = now();
    auto& stack = profile->stacks[l];
    if (ar->event == LUA_HOOKCALL || ar->event == LUA_HOOKTAILCALL) {
        // A tail call reuses its caller's CallInfo: the caller ends here.
        if (ar->event == LUA_HOOKTAILCALL && !stack.empty() && stack.back().call == ar->i_ci) {
            close(profile->stats[stack.back().key], stack.back().start, time);
            stack.pop_back();
        }
        if (!lua_getinfo(l, "Sn", ar))
            return;
        std::string key;
        if (ar->what && ar->what[0] == 'C') {
            key = "C:";
            key += ar->name ? ar->name : "?";
            // Name what require and getTexture were asked for: repeated loads are invisible otherwise.
            if (ar->name && (std::strcmp(ar->name, "require") == 0 || std::strcmp(ar->name, "getTexture") == 0)) {
                if (const char* local = lua_getlocal(l, ar, 1)) {
                    (void)local;
                    if (lua_type(l, -1) == LUA_TSTRING) {
                        key += ' ';
                        key += lua_tostring(l, -1);
                    }
                    lua_pop(l, 1);
                }
            }
        } else {
            key = ar->short_src;
            key += ':';
            key += std::to_string(ar->linedefined);
        }
        stack.push_back({ar->i_ci, std::move(key), time});
        return;
    }
    if (ar->event != LUA_HOOKRET)
        return;
    // Errors skip return hooks; frames left above this one are closed with it.
    while (!stack.empty()) {
        const bool match = stack.back().call == ar->i_ci;
        close(profile->stats[stack.back().key], stack.back().start, time);
        stack.pop_back();
        if (match)
            break;
    }
    if (time - profile->windowStart >= profile->frequency * windowSeconds)
        report(time);
}
}

void setInstructionHook(lua_State* l, lua_Hook budget, int count) noexcept
{
    if (!hookMask()) {
        lua_sethook(l, budget, budget ? LUA_MASKCOUNT : 0, budget ? count : 0);
        return;
    }
    // Lua keeps one hook per state, so the budget shares the profiler's.
    budgetHook = budget;
    lua_sethook(l, hook, hookMask() | (budget ? LUA_MASKCOUNT : 0), budget ? count : 0);
}

void finishLuaApiTrace() noexcept
{
    if (trace) {
        std::fclose(trace);
        trace = nullptr;
        observed.clear();
    }
}

void installLuaApiProfile(lua_State* l) noexcept
{
    wchar_t path[1024]{};
    const auto count = GetEnvironmentVariableW(L"PZRE_WORKSHOP_LUA_TRACE", path, 1024);
    if (count && count < 1024) {
        observed.clear();
        if (trace || _wfopen_s(&trace, path, L"wbx") == 0) {
            lua_sethook(l, hook, hookMask(), 0);
            log("Lua call tracing enabled", "PZRE_WORKSHOP_LUA_TRACE");
        } else {
            log("Cannot create new Lua trace", "Use a new output path for each process");
        }
    }
    wchar_t flag[2]{};
    if (GetEnvironmentVariableW(L"PZRE_WORKSHOP_LUA_API_PROFILE", flag, 2) != 1 || flag[0] != L'1')
        return;
    LARGE_INTEGER frequency{};
    if (!QueryPerformanceFrequency(&frequency))
        return;
    try {
        if (!profile)
            profile = new Profile;
        profile->frequency = frequency.QuadPart;
        profile->windowStart = now();
        // Threads created later copy this hook (lua_newthread).
        lua_sethook(l, hook, LUA_MASKCALL | LUA_MASKRET, 0);
        log("Lua API profile enabled", "PZRE_WORKSHOP_LUA_API_PROFILE=1");
    } catch (...) {
    }
}

void dumpLuaApi(lua_State* l) noexcept
{
    static bool dumped = false;
    wchar_t path[1024];
    const DWORD length = GetEnvironmentVariableW(L"PZRE_WORKSHOP_API_DUMP", path, 1024);
    if (dumped || length == 0 || length >= 1024 || !lua_checkstack(l, 8))
        return;
    dumped = true;
    FILE* out = nullptr;
    if (_wfopen_s(&out, path, L"wb") != 0 || !out)
        return;
    const int top = lua_gettop(l);
    const auto fields = [l, out](int table, const char* kind, const char* owner) {
        table = lua_absindex(l, table);
        lua_pushnil(l);
        while (lua_next(l, table)) {
            if (lua_type(l, -2) == LUA_TSTRING)
                fprintf(out, "%s\t%s\t%s\t%s\n", kind, owner, lua_tostring(l, -2),
                    isStockFallbackStub(l, -1) ? "stub" : lua_typename(l, lua_type(l, -1)));
            lua_pop(l, 1);
        }
    };
    lua_pushnil(l);
    while (lua_next(l, LUA_REGISTRYINDEX)) {
        if (lua_istable(l, -1)) {
            lua_pushliteral(l, "__metatable");
            lua_rawget(l, -2);
            if (lua_type(l, -1) == LUA_TSTRING) {
                const std::string name = lua_tostring(l, -1);
                lua_pushliteral(l, "__index");
                lua_rawget(l, -3);
                if (lua_istable(l, -1)) {
                    fields(-1, "class", name.c_str());
                    if (lua_getmetatable(l, -1)) {
                        fprintf(out, "fallback\t%s\n", name.c_str());
                        lua_pop(l, 1);
                    }
                } else if (lua_isfunction(l, -1)) {
                    fprintf(out, "dynamic\t%s\n", name.c_str());
                }
                lua_pop(l, 1);
            }
            lua_pop(l, 1);
        }
        lua_pop(l, 1);
    }
    lua_pushglobaltable(l);
    lua_pushnil(l);
    while (lua_next(l, -2)) {
        if (lua_type(l, -2) == LUA_TSTRING) {
            const std::string name = lua_tostring(l, -2);
            fprintf(out, "global\t%s\t%s\n", name.c_str(), isStockFallbackStub(l, -1) ? "stub" : lua_typename(l, lua_type(l, -1)));
            if (lua_istable(l, -1))
                fields(-1, "static", name.c_str());
        }
        lua_pop(l, 1);
    }
    lua_settop(l, top);
    fclose(out);
    log("Lua API dump written", "PZRE_WORKSHOP_API_DUMP");
}
}
