#include "animation_variables.hpp"
#include "actor_status.hpp"
#include "java_values.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "lua.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pzre {
namespace {
// ef4deb575 Player.anim.vars, pz_anim name and value intern tables, and typed writers.
constexpr size_t animVarsOffset = 0x24a0;
constexpr size_t actionIndexOffset = 0xc10;
constexpr size_t actionRowSize = 0x50;
constexpr uintptr_t actionRowsRva = 0x28f4f10;
constexpr uintptr_t namesRva = 0x28f4f28;
constexpr uintptr_t stringsRva = 0x28f4f50;
constexpr uintptr_t writeBoolRva = 0x0fd5a0;
constexpr uintptr_t writeFloatRva = 0x0fd620;
constexpr uintptr_t writeStringRva = 0x0fd640;
constexpr uintptr_t clearRva = 0x0fdc70;
constexpr uintptr_t assignEventValueRva = 0x0fd070;
constexpr uintptr_t reportEventRva = 0x0ff210;
constexpr uintptr_t forceAnimationStateRva = 0x105430;
constexpr uintptr_t syncVariablesRva = 0x53a660;
constexpr uintptr_t f95SyncVariablesRva = 0x7051a0;
constexpr uintptr_t f95ReportEventRva = 0x403110;
constexpr uintptr_t f95ApplyClipEventRva = 0x4047d0;
constexpr size_t slotCount = 256;
constexpr size_t stringCount = static_cast<size_t>((std::numeric_limits<uint16_t>::max)()) + 1;
constexpr uint8_t performingAction = 2;
constexpr uint8_t performingActionName = 100;

struct PreviewAnimationLayout {
    uintptr_t actionRows, names, strings, writeBool, writeFloat, writeString, forceState, clear;
};

constexpr PreviewAnimationLayout ef4Animation{
    actionRowsRva, namesRva, stringsRva, writeBoolRva, writeFloatRva, writeStringRva,
    forceAnimationStateRva, clearRva
};
constexpr PreviewAnimationLayout deb8Animation{
    0x290e830, 0x290e848, 0x290e870, 0x5e6a80, 0x5e6b00, 0x5e6b20, 0x5ee910, 0
};
constexpr PreviewAnimationLayout fiveAcAnimation{
    0xbfbbe0, 0xbfbbf8, 0xbfbc20, 0x506060, 0x5060e0, 0x506100, 0x50def0, 0
};
constexpr PreviewAnimationLayout f95Animation{
    0xe61d30, 0xe61d48, 0xe61d70, 0x4014a0, 0x401520, 0x401540, 0x409330, 0x401b70
};
constexpr PreviewAnimationLayout eightEAnimation{
    0x2c15700, 0x2c15718, 0x2c15740, 0x13d160, 0x13d1e0, 0x13d200, 0x144ff0, 0x13d830
};
constexpr PreviewAnimationLayout d4Animation{
    0x2933f90, 0x2933fa8, 0x2933fd0, 0x6a99f0, 0x6a9a70, 0x6a9a90, 0x6b1880, 0x6aa0c0
};
constexpr PreviewAnimationLayout a56Animation{
    0xefdc30, 0xefdc48, 0xefdc70, 0x102700, 0x102780, 0x1027a0, 0x10a590, 0x102dd0
};
constexpr PreviewAnimationLayout b1Animation{
    0x2bddf60, 0x2bddf78, 0x2bddfa0, 0x2e9d10, 0x2e9d90, 0x2e9db0, 0x2f1ba0, 0x2ea3e0
};
constexpr PreviewAnimationLayout c7Animation{
    0x2c59a10, 0x2c59a28, 0x2c59a50, 0x6b6790, 0x6b6810, 0x6b6830, 0x6bd870, 0x6b6940
};

const PreviewAnimationLayout& previewAnimationLayout() noexcept
{
    if (eightELayout())
        return pzre::c7Layout() ? c7Animation : pzre::b1Layout() ? b1Animation : pzre::a56Layout() ? a56Animation : pzre::d4Layout() ? d4Animation : eightEAnimation;
    if (f95Layout())
        return f95Animation;
    if (fiveAcLayout())
        return fiveAcAnimation;
    return deb8Layout() ? deb8Animation : ef4Animation;
}

struct OdinString {
    const char* data;
    int64_t size;
};

struct Strings {
    const OdinString* rows;
    int64_t count;
};

enum class Kind : uint8_t { Unset, Bool, Float, String };

struct AnimRow {
    Kind kind;
    uint8_t boolean;
    float number;
    uint16_t text;
};
static_assert(sizeof(AnimRow) == 12 && offsetof(AnimRow, number) == 4 && offsetof(AnimRow, text) == 8);

struct ScriptedAction {
    int64_t id;
    std::optional<AnimRow> active;
    std::optional<AnimRow> name;
};

struct Registry {
    uint64_t world = 0;
    Strings names{};
    std::unordered_map<std::string, int64_t> indexes;
    std::unordered_map<int64_t, std::unordered_map<std::string, AnimationValue>> privateValues;
    std::unordered_map<unsigned char*, ScriptedAction> scriptedActions;
    std::unordered_map<uint8_t, AnimRow> f95PlayerOverrides;
};

thread_local Registry registry;
struct ClipEvent {
    uint16_t name, parameter;
};
thread_local bool captureClipEvents = false;
thread_local std::vector<ClipEvent> pendingClipEvents;
using AnimationRows = std::unordered_map<int64_t, AnimRow>;
std::unordered_map<const unsigned char*, AnimationRows> extendedRows;
std::shared_mutex extendedLock;
jclass booleanClass = nullptr;
jclass floatClass = nullptr;
jmethodID boxBoolean = nullptr;
jmethodID boxFloat = nullptr;

template<class T>
T load(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

std::string_view text(const OdinString& value) noexcept
{
    if (value.size <= 0 || !readable(value.data, static_cast<size_t>(value.size)))
        return {};
    return {value.data, static_cast<size_t>(value.size)};
}

const unsigned char* executable() noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image;
}

unsigned char* variables(uint64_t world, int64_t id, const unsigned char* image, bool writable) noexcept
{
    auto* actor = id == 0 ? const_cast<unsigned char*>(image + (f95Layout() ? f95PlayerRva : ef4PlayerRva)) :
        nativeSurvivorBody(world, id, writable);
    if (!actor || !readable(actor + animVarsOffset, sizeof(AnimRow) * slotCount, writable))
        return nullptr;
    return actor + animVarsOffset;
}

bool valid(const Strings& strings, size_t limit) noexcept
{
    return strings.count >= 0 && static_cast<uint64_t>(strings.count) <= limit &&
        (!strings.count || readable(strings.rows, static_cast<size_t>(strings.count) * sizeof(OdinString)));
}

int64_t slotFor(uint64_t world, const unsigned char* image, const std::string& key,
    uintptr_t table = namesRva)
{
    if (registry.world != world)
        registry = Registry{world, {}, {}, {}, {}, {}};
    const auto names = load<Strings>(image + table);
    if (names.rows != registry.names.rows || names.count != registry.names.count) {
        if (!valid(names, (std::numeric_limits<size_t>::max)() / sizeof(OdinString)))
            return -1;
        std::unordered_map<std::string, int64_t> indexes;
        indexes.reserve(static_cast<size_t>(names.count));
        for (int64_t i = 0; i < names.count; ++i) {
            auto name = animationVariableKey(text(names.rows[i]));
            if (!name.empty())
                indexes.emplace(std::move(name), i);
        }
        registry.indexes = std::move(indexes);
        registry.names = names;
    }
    const auto found = registry.indexes.find(key);
    return found == registry.indexes.end() ? -1 : found->second;
}

bool physicalSlot(int64_t index) noexcept
{
    return index >= 0 && static_cast<uint64_t>(index) < slotCount;
}

AnimRow readExtendedRow(const unsigned char* values, int64_t index)
{
    const std::shared_lock lock(extendedLock);
    const auto actor = extendedRows.find(values);
    if (actor == extendedRows.end())
        return {};
    const auto row = actor->second.find(index);
    return row == actor->second.end() ? AnimRow{} : row->second;
}

void storeExtendedRow(const unsigned char* values, int64_t index, const AnimRow& row)
{
    const std::unique_lock lock(extendedLock);
    if (row.kind != Kind::Unset) {
        extendedRows[values].insert_or_assign(index, row);
        return;
    }
    const auto actor = extendedRows.find(values);
    if (actor == extendedRows.end())
        return;
    actor->second.erase(index);
    if (actor->second.empty())
        extendedRows.erase(actor);
}

bool extendedSlot(const unsigned char* image, int64_t index) noexcept
{
    return index >= static_cast<int64_t>(slotCount) && index < load<Strings>(image + namesRva).count;
}

const AnimRow* engineReadAnimationRow(const unsigned char* values, int64_t index) noexcept
{
    static constexpr AnimRow empty{};
    if (!values)
        return &empty;
    if (physicalSlot(index))
        return reinterpret_cast<const AnimRow*>(values + static_cast<size_t>(index) * sizeof(AnimRow));
    try {
        if (extendedSlot(executable(), index)) {
            // The caller immediately uses this row for its original value conversion.
            thread_local AnimRow result{};
            result = readExtendedRow(values, index);
            return &result;
        }
    } catch (...) {
    }
    return &empty;
}

void engineSetAnimationRow(unsigned char* values, int64_t index, uint16_t value, void* context) noexcept
{
    const auto* image = executable();
    using Assign = void (*)(void*, uint16_t, void*);
    auto assign = reinterpret_cast<Assign>(image + assignEventValueRva);
    if (physicalSlot(index)) {
        assign(values + static_cast<size_t>(index) * sizeof(AnimRow), value, context);
        return;
    }
    try {
        if (extendedSlot(image, index)) {
            auto row = readExtendedRow(values, index);
            assign(&row, value, context);
            storeExtendedRow(values, index, row);
        }
    } catch (...) {
        log("Could not assign animation event variable", "extended actor value");
    }
}

void engineClearAnimationRow(unsigned char* values, int64_t index) noexcept
{
    const auto clearPayload = [](AnimRow& row) noexcept {
        row.boolean = 0;
        row.number = 0;
        row.text = 0;
    };
    if (physicalSlot(index)) {
        auto& row = *reinterpret_cast<AnimRow*>(values + static_cast<size_t>(index) * sizeof(AnimRow));
        clearPayload(row);
        return;
    }
    try {
        const std::unique_lock lock(extendedLock);
        const auto actor = extendedRows.find(values);
        if (actor != extendedRows.end()) {
            const auto row = actor->second.find(index);
            if (row != actor->second.end())
                clearPayload(row->second);
        }
    } catch (...) {
        log("Could not clear animation event variable", "extended actor value");
    }
}

AnimationValue readSlot(const unsigned char* image, const AnimRow& row)
{
    switch (row.kind) {
    case Kind::Bool: return row.boolean != 0;
    case Kind::Float: return row.number;
    case Kind::String: {
        const auto strings = load<Strings>(image + previewAnimationLayout().strings);
        if (valid(strings, stringCount) && row.text < strings.count)
            return std::string(text(strings.rows[row.text]));
        break;
    }
    case Kind::Unset: break;
    }
    return {};
}

bool writeSlot(const unsigned char* image, unsigned char* values, uint8_t slot, void* context,
    const AnimationValue& value)
{
    const auto& layout = previewAnimationLayout();
    if (const auto* b = std::get_if<bool>(&value)) {
        using WriteBool = void (*)(void*, uint8_t, uint8_t);
        reinterpret_cast<WriteBool>(image + layout.writeBool)(values, slot, *b ? 1 : 0);
    } else if (const auto* number = std::get_if<float>(&value)) {
        if (!std::isfinite(*number))
            return false;
        const auto kind = load<AnimRow>(values + slot * sizeof(AnimRow)).kind;
        const auto strings = load<Strings>(image + layout.strings);
        if (kind == Kind::String && (!valid(strings, stringCount) || strings.count == stringCount))
            return false;
        using WriteFloat = void (*)(void*, uint8_t, float, void*);
        reinterpret_cast<WriteFloat>(image + layout.writeFloat)(values, slot, *number, context);
    } else if (const auto* string = std::get_if<std::string>(&value)) {
        const auto strings = load<Strings>(image + layout.strings);
        if (!valid(strings, stringCount) || strings.count == stringCount)
            return false;
        using WriteString = void (*)(void*, uint32_t, const OdinString*, void*);
        const OdinString native{string->data(), static_cast<int64_t>(string->size())};
        reinterpret_cast<WriteString>(image + layout.writeString)(values, slot, &native, context);
    } else {
        if (!layout.clear)
            return false;
        using Clear = void (*)(void*, uint8_t);
        reinterpret_cast<Clear>(image + layout.clear)(values, slot);
    }
    return true;
}

bool writeIndexedSlot(const unsigned char* image, unsigned char* values, int64_t slot, void* context,
    const AnimationValue& value)
{
    if (physicalSlot(slot))
        return writeSlot(image, values, static_cast<uint8_t>(slot), context, value);
    if (slot < 0)
        return false;
    auto row = readExtendedRow(values, slot);
    if (!writeSlot(image, reinterpret_cast<unsigned char*>(&row), 0, context, value))
        return false;
    storeExtendedRow(values, slot, row);
    return true;
}

void rememberScriptedAction(unsigned char* values, uint8_t slot, int64_t id, const AnimationValue& value)
{
    auto entry = registry.scriptedActions.find(values);
    const bool activate = slot == performingAction && std::get_if<bool>(&value) && std::get<bool>(value);
    const auto* name = std::get_if<std::string>(&value);
    const bool nameAction = slot == performingActionName && name && !name->empty();
    if (activate || nameAction) {
        if (entry == registry.scriptedActions.end() || entry->second.id != id)
            entry = registry.scriptedActions.insert_or_assign(values, ScriptedAction{id, {}, {}}).first;
        auto& row = activate ? entry->second.active : entry->second.name;
        row = load<AnimRow>(values + slot * sizeof(AnimRow));
    } else if (entry != registry.scriptedActions.end()) {
        (slot == performingAction ? entry->second.active : entry->second.name).reset();
        if (!entry->second.active && !entry->second.name)
            registry.scriptedActions.erase(entry);
    }
}

jboolean JNICALL supported(JNIEnv*, jclass) noexcept
{
    return ef4Layout() ? JNI_TRUE : JNI_FALSE;
}

jobject JNICALL readVariable(JNIEnv* env, jclass, jlong world, jlong id, jstring key) noexcept
{
    if (!key)
        return nullptr;
    try {
        const auto value = readAnimationVariable(static_cast<uint64_t>(world), id, luaString(env, key));
        jvalue argument{};
        if (const auto* b = std::get_if<bool>(&value)) {
            argument.z = *b ? JNI_TRUE : JNI_FALSE;
            return env->CallStaticObjectMethodA(booleanClass, boxBoolean, &argument);
        }
        if (const auto* number = std::get_if<float>(&value)) {
            argument.f = *number;
            return env->CallStaticObjectMethodA(floatClass, boxFloat, &argument);
        }
        if (const auto* string = std::get_if<std::string>(&value))
            return javaString(env, *string);
    } catch (...) {
    }
    return nullptr;
}

jboolean JNICALL writeVariable(JNIEnv* env, jclass, jlong world, jlong id, jstring key, jint kind,
    jfloat number, jstring string) noexcept
{
    if (!key)
        return JNI_FALSE;
    try {
        AnimationValue value;
        switch (static_cast<Kind>(kind)) {
        case Kind::Bool: value = number != 0; break;
        case Kind::Float: value = number; break;
        case Kind::String:
            if (!string)
                return JNI_FALSE;
            value = luaString(env, string);
            break;
        case Kind::Unset: break;
        default: return JNI_FALSE;
        }
        return writeAnimationVariable(static_cast<uint64_t>(world), id, luaString(env, key), value)
            ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean JNICALL reportEvent(JNIEnv* env, jclass, jlong world, jlong id, jstring event) noexcept
{
    try {
        return event && reportActorAnimationEvent(static_cast<uint64_t>(world), id, luaString(env, event))
            ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}
}

std::string animationVariableKey(std::string_view key)
{
    const auto first = key.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string_view::npos)
        return {};
    const auto last = key.find_last_not_of(" \t\r\n\f\v");
    std::string folded(key.substr(first, last - first + 1));
    for (auto& c : folded) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    }
    return folded;
}

AnimationValue readAnimationVariable(uint64_t world, int64_t id, std::string_view key)
{
    const auto* image = executable();
    if (!ef4Layout() || !image || !nativeSurvivorContext(world))
        return {};
    const auto* values = variables(world, id, image, false);
    const auto normalized = animationVariableKey(key);
    if (!values || normalized.empty())
        return {};
    const auto slot = slotFor(world, image, normalized);
    if (slot >= 0)
        return readSlot(image, *engineReadAnimationRow(values, slot));
    const auto actor = registry.privateValues.find(id);
    if (actor == registry.privateValues.end())
        return {};
    const auto value = actor->second.find(normalized);
    return value == actor->second.end() ? AnimationValue{} : value->second;
}

bool writeAnimationVariable(uint64_t world, int64_t id, std::string_view key, const AnimationValue& value)
{
    const auto* image = executable();
    if (!ef4Layout() || !image)
        return false;
    auto* context = nativeSurvivorContext(world, true);
    auto* values = context ? variables(world, id, image, true) : nullptr;
    auto normalized = animationVariableKey(key);
    if (!values || normalized.empty())
        return false;
    const auto slot = slotFor(world, image, normalized);
    if (slot >= 0) {
        if (!writeIndexedSlot(image, values, slot, context, value))
            return false;
        if (slot == performingAction || slot == performingActionName)
            rememberScriptedAction(values, static_cast<uint8_t>(slot), id, value);
        return true;
    }
    if (std::holds_alternative<std::monostate>(value)) {
        auto actor = registry.privateValues.find(id);
        if (actor != registry.privateValues.end())
            actor->second.erase(normalized);
    } else {
        // Private mod variables share a Lua and Java store scoped to this actor.
        registry.privateValues[id].insert_or_assign(std::move(normalized), value);
    }
    return true;
}

AnimationValue readLocalAnimationVariable(uint64_t world, std::string_view key, void* context)
{
    if (!f95Layout())
        return readAnimationVariable(world, 0, key);
    const auto* image = executable();
    const auto* values = context ? variables(world, 0, image, false) : nullptr;
    const auto normalized = animationVariableKey(key);
    if (!values || normalized.empty())
        return {};
    const auto slot = slotFor(world, image, normalized, f95Animation.names);
    if (physicalSlot(slot))
        return readSlot(image, load<AnimRow>(values + static_cast<size_t>(slot) * sizeof(AnimRow)));
    const auto actor = registry.privateValues.find(0);
    if (actor == registry.privateValues.end())
        return {};
    const auto value = actor->second.find(normalized);
    return value == actor->second.end() ? AnimationValue{} : value->second;
}

bool writeLocalAnimationVariable(uint64_t world, std::string_view key, const AnimationValue& value, void* context)
{
    if (!f95Layout())
        return writeAnimationVariable(world, 0, key, value);
    const auto* image = executable();
    auto* values = context ? variables(world, 0, image, true) : nullptr;
    auto normalized = animationVariableKey(key);
    if (!values || normalized.empty())
        return false;
    const auto slot = slotFor(world, image, normalized, f95Animation.names);
    const bool clear = std::holds_alternative<std::monostate>(value);
    if (physicalSlot(slot)) {
        const auto index = static_cast<uint8_t>(slot);
        if (!writeSlot(image, values, index, context, value))
            return false;
        if (clear)
            registry.f95PlayerOverrides.erase(index);
        else
            registry.f95PlayerOverrides.insert_or_assign(index, load<AnimRow>(values + index * sizeof(AnimRow)));
    } else if (clear) {
        if (const auto actor = registry.privateValues.find(0); actor != registry.privateValues.end())
            actor->second.erase(normalized);
    } else {
        registry.privateValues[0].insert_or_assign(std::move(normalized), value);
    }
    return true;
}

bool setPreviewAnimationState(unsigned char* animator, std::string_view state, void* context)
{
    const auto* image = executable();
    const auto key = animationVariableKey(state);
    if (!animator || !context || key.empty())
        return false;
    const auto& layout = previewAnimationLayout();
    struct ActionRows { const unsigned char* data; int64_t count; };
    const auto rows = load<ActionRows>(image + layout.actionRows);
    if (!rows.data || rows.count <= 0 || rows.count > INT32_MAX ||
        !readable(rows.data, static_cast<size_t>(rows.count) * actionRowSize))
        return false;
    const auto current = load<int64_t>(animator + actionIndexOffset);
    if (current >= 0 && current < rows.count &&
        animationVariableKey(text(load<OdinString>(rows.data + current * actionRowSize))) == key)
        return true;

    for (int64_t i = 0; i < rows.count; ++i) {
        const auto name = load<OdinString>(rows.data + i * actionRowSize);
        if (animationVariableKey(text(name)) != key)
            continue;
        // anim_state_of requires an existing case-sensitive name.
        using Force = void (*)(unsigned char*, const OdinString*, void*);
        reinterpret_cast<Force>(image + layout.forceState)(animator, &name, context);
        return true;
    }
    return false;
}

bool setPreviewAnimationVariable(uint64_t world, unsigned char* animator, std::string_view key,
    const AnimationValue& value, void* context)
{
    const auto* image = executable();
    const auto normalized = animationVariableKey(key);
    if (!animator || !context || normalized.empty())
        return false;
    if (bridgeLayout() || f95Layout() || eightELayout()) {
        const auto slot = slotFor(world, image, normalized, previewAnimationLayout().names);
        return physicalSlot(slot) && writeSlot(image, animator, static_cast<uint8_t>(slot), context, value);
    }
    return writeIndexedSlot(image, animator, slotFor(world, image, normalized), context, value);
}

void forgetPreviewAnimationVariables(const unsigned char* animator) noexcept
{
    const std::unique_lock lock(extendedLock);
    extendedRows.erase(animator);
}

std::string_view readPlayerAnimationAction(uint64_t world, void* context) noexcept
{
    const auto* image = executable();
    if (!image || (f95Layout() ? !context : (!ef4Layout() || !nativeSurvivorContext(world))))
        return {};
    struct ActionRows { const unsigned char* data; int64_t count; };
    const auto rows = load<ActionRows>(image + previewAnimationLayout().actionRows);
    const uintptr_t player = f95Layout() ? f95PlayerRva : ef4PlayerRva;
    const auto index = load<int64_t>(image + player + animVarsOffset + actionIndexOffset);
    if (!rows.data || index < 0 || index >= rows.count || index >= INT32_MAX)
        return {};
    const auto* row = rows.data + static_cast<size_t>(index) * actionRowSize;
    return readable(row, sizeof(OdinString)) ? text(load<OdinString>(row)) : std::string_view{};
}

bool reportActorAnimationEvent(uint64_t world, int64_t id, std::string_view event)
{
    const auto* image = executable();
    auto* context = nativeSurvivorContext(world, true);
    if (!ef4Layout() || !image || !context)
        return false;
    auto* animator = variables(world, id, image, true);
    const auto name = animationVariableKey(event);
    const auto strings = load<Strings>(image + stringsRva);
    if (!animator || name.empty() || !valid(strings, stringCount))
        return false;
    using Report = void (*)(unsigned char*, uint16_t, int64_t, void*);
    for (int64_t index = 0; index < strings.count; ++index) {
        const auto entry = text(strings.rows[index]);
        if (entry.size() == name.size() && std::equal(entry.begin(), entry.end(), name.begin(), [](char a, char b) {
            return (a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a) == b;
        })) {
            // Graph conditions and named animation events share native interned string IDs.
            reinterpret_cast<Report>(image + reportEventRva)(animator, static_cast<uint16_t>(index), -1, context);
            return true;
        }
    }
    return false;
}

bool reportLocalAnimationEvent(uint64_t world, std::string_view event, void* context)
{
    if (!f95Layout())
        return reportActorAnimationEvent(world, 0, event);
    const auto* image = executable();
    auto* animator = context ? variables(world, 0, image, true) : nullptr;
    if (!animator || event.empty())
        return false;
    const auto strings = load<Strings>(image + f95Animation.strings);
    if (!valid(strings, stringCount))
        return false;
    const auto name = animationVariableKey(event);
    using Report = void (*)(unsigned char*, uint16_t, int64_t, void*);
    for (int64_t index = 1; index < strings.count; ++index) {
        const auto entry = text(strings.rows[index]);
        if (entry.size() == name.size() && std::equal(entry.begin(), entry.end(), name.begin(), [](char a, char b) {
            return (a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a) == b;
        })) {
            reinterpret_cast<Report>(image + f95ReportEventRva)(animator, static_cast<uint16_t>(index), -1, context);
            return true;
        }
    }
    return false;
}

void captureLocalAnimationEvents(bool active) noexcept
{
    pendingClipEvents.clear();
    captureClipEvents = active;
}

void pushLocalAnimationEvents(lua_State* state)
{
    if (pendingClipEvents.empty()) {
        lua_pushnil(state);
        return;
    }
    const auto strings = load<Strings>(executable() + f95Animation.strings);
    if (!valid(strings, stringCount)) {
        pendingClipEvents.clear();
        lua_pushnil(state);
        return;
    }
    lua_createtable(state, static_cast<int>(pendingClipEvents.size()) * 2, 0);
    int index = 0;
    for (const auto event : pendingClipEvents) {
        const auto name = event.name < strings.count ? text(strings.rows[event.name]) : std::string_view{};
        if (name.empty())
            continue;
        const auto parameter = event.parameter < strings.count ?
            text(strings.rows[event.parameter]) : std::string_view{};
        lua_pushlstring(state, name.data(), name.size());
        lua_rawseti(state, -2, ++index);
        lua_pushlstring(state, parameter.empty() ? "" : parameter.data(), parameter.size());
        lua_rawseti(state, -2, ++index);
    }
    pendingClipEvents.clear();
}

void pushExtendedAnimationVariables(lua_State* state, const unsigned char* body)
{
    const auto* image = executable();
    const auto names = load<Strings>(image + namesRva);
    AnimationRows snapshot;
    {
        const std::shared_lock lock(extendedLock);
        const auto actor = extendedRows.find(body + animVarsOffset);
        if (actor != extendedRows.end())
            snapshot = actor->second;
    }
    lua_newtable(state);
    if (!valid(names, (std::numeric_limits<size_t>::max)() / sizeof(OdinString)))
        return;
    for (const auto& entry : snapshot) {
        if (entry.first < static_cast<int64_t>(slotCount) || entry.first >= names.count)
            continue;
        const auto name = text(names.rows[entry.first]);
        const auto value = readSlot(image, entry.second);
        if (name.empty() || std::holds_alternative<std::monostate>(value))
            continue;
        lua_pushlstring(state, name.data(), name.size());
        if (const auto* boolean = std::get_if<bool>(&value))
            lua_pushboolean(state, *boolean);
        else if (const auto* number = std::get_if<float>(&value)) {
            if (!std::isfinite(*number)) {
                lua_pop(state, 1);
                continue;
            }
            lua_pushnumber(state, *number);
        } else {
            const auto& string = std::get<std::string>(value);
            lua_pushlstring(state, string.data(), string.size());
        }
        lua_rawset(state, -3);
    }
}

void restoreExtendedAnimationVariables(lua_State* state, int table, const unsigned char* body, void* context)
{
    if (!context || !lua_istable(state, table))
        return;
    table = lua_absindex(state, table);
    const auto* image = executable();
    const auto world = worldSaveState().revision;
    AnimationRows loaded;
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        if (lua_type(state, -2) == LUA_TSTRING) {
            size_t length = 0;
            const auto* data = lua_tolstring(state, -2, &length);
            const auto slot = slotFor(world, image, animationVariableKey({data, length}));
            if (extendedSlot(image, slot)) {
                AnimationValue value;
                switch (lua_type(state, -1)) {
                case LUA_TBOOLEAN: value = lua_toboolean(state, -1) != 0; break;
                case LUA_TNUMBER: value = static_cast<float>(lua_tonumber(state, -1)); break;
                case LUA_TSTRING: {
                    data = lua_tolstring(state, -1, &length);
                    value = std::string(data, length);
                    break;
                }
                default: break;
                }
                AnimRow row{};
                if (!std::holds_alternative<std::monostate>(value) &&
                    writeSlot(image, reinterpret_cast<unsigned char*>(&row), 0, context, value))
                    loaded.try_emplace(slot, row);
            }
        }
        lua_pop(state, 1);
    }
    const std::unique_lock lock(extendedLock);
    const auto* values = body + animVarsOffset;
    if (loaded.empty())
        extendedRows.erase(values);
    else
        extendedRows.insert_or_assign(values, std::move(loaded));
}

void forgetAnimationVariables(uint64_t world, int64_t id, const unsigned char* body) noexcept
{
    if (!body && id == 0 && ef4Layout())
        body = executable() + ef4PlayerRva;
    if (body) {
        const std::unique_lock lock(extendedLock);
        extendedRows.erase(body + animVarsOffset);
    }
    if (registry.world != world)
        return;
    registry.privateValues.erase(id);
    if (id == 0)
        registry.f95PlayerOverrides.clear();
    for (auto entry = registry.scriptedActions.begin(); entry != registry.scriptedActions.end();) {
        if (entry->second.id == id)
            entry = registry.scriptedActions.erase(entry);
        else
            ++entry;
    }
}

void clearAnimationVariables() noexcept
{
    registry = Registry{};
    captureLocalAnimationEvents(false);
    const std::unique_lock lock(extendedLock);
    extendedRows.clear();
}

bool bindAnimationVariables(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeAnimation");
    if (!type)
        return false;
    booleanClass = retainClass(env, "java/lang/Boolean");
    floatClass = retainClass(env, "java/lang/Float");
    if (!booleanClass || !floatClass)
        return false;
    boxBoolean = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");
    boxFloat = env->GetStaticMethodID(floatClass, "valueOf", "(F)Ljava/lang/Float;");
    if (!boxBoolean || !boxFloat)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("supported"), const_cast<char*>("()Z"), reinterpret_cast<void*>(supported)},
        {const_cast<char*>("read"), const_cast<char*>("(JJLjava/lang/String;)Ljava/lang/Object;"),
            reinterpret_cast<void*>(readVariable)},
        {const_cast<char*>("write"), const_cast<char*>("(JJLjava/lang/String;IFLjava/lang/String;)Z"),
            reinterpret_cast<void*>(writeVariable)},
        {const_cast<char*>("report"), const_cast<char*>("(JJLjava/lang/String;)Z"), reinterpret_cast<void*>(reportEvent)},
    };
    return env->RegisterNatives(type, methods, static_cast<jint>(sizeof methods / sizeof *methods)) == JNI_OK;
}

void syncActorAnimation(unsigned char* actor, uint32_t flags, void* context) noexcept
{
    using Sync = void (*)(unsigned char*, uint32_t, void*);
    reinterpret_cast<Sync>(executable() + syncVariablesRva)(actor, flags, context);
    if (registry.scriptedActions.empty() || registry.world != worldSaveState().revision)
        return;
    auto* values = actor + animVarsOffset;
    const auto entry = registry.scriptedActions.find(values);
    if (entry == registry.scriptedActions.end() || !entry->second.active || !entry->second.name)
        return;
    // Native synchronization fills these two slots from its item queue. An active script owns its pair.
    std::memcpy(values + performingAction * sizeof(AnimRow), &*entry->second.active, sizeof(AnimRow));
    std::memcpy(values + performingActionName * sizeof(AnimRow), &*entry->second.name, sizeof(AnimRow));
}

void syncF95PlayerAnimation(unsigned char* actor, uint32_t flags, void* context) noexcept
{
    const auto* image = executable();
    using Sync = void (*)(unsigned char*, uint32_t, void*);
    reinterpret_cast<Sync>(image + f95SyncVariablesRva)(actor, flags, context);
    if (registry.f95PlayerOverrides.empty() || actor != image + f95PlayerRva ||
        registry.world != worldSaveState().revision)
        return;
    // The fork derives its action variables from the native item queue before evaluating the graph.
    auto* values = actor + animVarsOffset;
    for (const auto& [index, row] : registry.f95PlayerOverrides)
        std::memcpy(values + index * sizeof(AnimRow), &row, sizeof row);
}

void applyF95ClipEvent(unsigned char* animator, int64_t layer, const unsigned char* event, void* context) noexcept
{
    const auto* image = executable();
    if (captureClipEvents && animator == image + f95PlayerRva + animVarsOffset) {
        // The record keeps the interned name even for events with no native character handler.
        const auto name = load<uint16_t>(event + 8);
        if (name) {
            try {
                pendingClipEvents.push_back({name, load<uint16_t>(event + 0xe)});
            } catch (const std::bad_alloc&) {
                captureClipEvents = false;
            }
        }
    }
    using Apply = void (*)(unsigned char*, int64_t, const unsigned char*, void*);
    reinterpret_cast<Apply>(image + f95ApplyClipEventRva)(animator, layer, event, context);
}
}

extern "C" __declspec(dllexport) void PzreEf4SyncActorAnimation(unsigned char* actor, uint32_t flags, void* context) noexcept
{
    pzre::syncActorAnimation(actor, flags, context);
}

extern "C" __declspec(dllexport) void PzreF95SyncPlayerAnimation(unsigned char* actor, uint32_t flags, void* context) noexcept
{
    pzre::syncF95PlayerAnimation(actor, flags, context);
}

extern "C" __declspec(dllexport) void PzreF95ApplyClipEvent(unsigned char* animator, int64_t layer,
    const unsigned char* event, void* context) noexcept
{
    pzre::applyF95ClipEvent(animator, layer, event, context);
}

extern "C" __declspec(dllexport) const void* PzreEf4ReadAnimationRow(const unsigned char* variables, int64_t index) noexcept
{
    return pzre::engineReadAnimationRow(variables, index);
}

extern "C" __declspec(dllexport) void PzreEf4SetAnimationRow(unsigned char* variables, int64_t index, uint16_t value, void* context) noexcept
{
    pzre::engineSetAnimationRow(variables, index, value, context);
}

extern "C" __declspec(dllexport) void PzreEf4ClearAnimationRow(unsigned char* variables, int64_t index) noexcept
{
    pzre::engineClearAnimationRow(variables, index);
}
