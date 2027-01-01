#include "survivor_state.hpp"
#include "actor_status.hpp"
#include "java_values.hpp"
#include "lua_inventory.hpp"
#include "lua_skills.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace pzre {
namespace {
// Player 0x302ebf8, Body_Damage 0x3040e60, Stats 0x3041bc8,
// Nutrition 0x2ffa648 and Skills 0x3043b88 in the ef4deb575 Odin type table.
constexpr size_t flagsOffset = 0x2199;
constexpr size_t statsOffset = 0xa6b4;
constexpr size_t nutritionOffset = 0xa6f8;
constexpr size_t deb8NutritionOffset = 0xa6f0;
constexpr size_t skillsOffset = 0xa8c0;
constexpr size_t eightESkillsOffset = 0xa8b8;
constexpr size_t levelOffset = 0x1b8;
constexpr size_t skillVersionOffset = 0x3cc;
constexpr size_t professionOffset = 0x3c8;
constexpr uintptr_t professionCountRva = 0x2c3e560;
constexpr uintptr_t recomputeBodyHealthRva = 0x2a58b0;
constexpr size_t partCount = 17;
constexpr size_t partStride = 0x6c;
constexpr size_t perkCount = 55;
constexpr uintptr_t levelThresholdRva = 0x53b1d0;
constexpr uintptr_t awardXpRva = 0x53d830;
constexpr FamilyRva familyAwardXpRva{0x719490, 0xfbba0, 0x5b2850, 0x710db0, 0x203940};
constexpr FamilyRva familySkillDefinitionsRva{0x2f59b58, 0x2c78418, 0x12424c8, 0x2f22928, 0x2fabeb8};
constexpr FamilyRva familySkillPhysicalTraitsRva{0x716b10, 0xf9220, 0x5afed0, 0x70eda0, 0x202510};
constexpr size_t eightESkillDefinitionSize = 0xe8;
constexpr int skillMaxLevel = 20;
constexpr uintptr_t ef4MoodleLevelRva = 0x1f12e0;
constexpr uintptr_t deb8MoodleLevelRva = 0x684190;
constexpr uintptr_t fiveAcMoodleLevelRva = 0x91a10;
constexpr uintptr_t f95MoodleLevelRva = 0x2d4d20;
constexpr FamilyRva familyMoodleLevelRva{0x3c7400, 0x6681f0, 0x621640, 0x71f190, 0x263c50};

// Order matches NativeCharacterVitals.Stat. These are native-scale fields.
constexpr size_t liveStatOffsets[]{
    0xa6b4, 0xa6b8, 0xa6bc, 0xa6c0, 0xa6c4, 0xa6c8, 0xa6cc, 0xa6d0,
    0xa6d4, 0xa6d8, 0xa6dc, 0xa6e0, 0x2154, 0x1e04, 0x2140, 0x1dfc,
    nativeBodyDamageOffset + nativeCoreTemperatureOffset
};
constexpr int firstBodyStat = 12;
constexpr int temperatureStat = 16;
constexpr std::array<unsigned char, 4> signature{'P', 'Z', 'S', 1};

struct Snapshot {
    std::array<unsigned char, signature.size()> version;
    std::array<unsigned char, nativeBodyDamageSize> body;
    std::array<unsigned char, 0x34> stats;
    std::array<unsigned char, 0x20> nutrition;
    // The remaining Skills bytes reference mechanic jobs and their live item IDs.
    std::array<unsigned char, 0x500> skills;
    std::array<unsigned char, 3> flags;
};
static_assert(sizeof(Snapshot) == 4 + 0xac0 + 0x34 + 0x20 + 0x500 + 3);

template<class T>
T read(const unsigned char* source) noexcept
{
    T value{};
    std::memcpy(&value, source, sizeof(value));
    return value;
}

bool valid(const Snapshot& snapshot, const unsigned char* image) noexcept
{
    if (snapshot.version != signature ||
        std::any_of(snapshot.flags.begin(), snapshot.flags.end(), [](unsigned char flag) { return flag > 1; }))
        return false;

    const auto* body = snapshot.body.data();
    const float maximum = read<float>(body + 0x730);
    const float overall = read<float>(body + 0x738);
    if (!std::isfinite(maximum) || maximum <= 0.f || !std::isfinite(overall) || overall < 0.f || overall > 100.f)
        return false;
    for (size_t index = 0; index < partCount; ++index) {
        const float health = read<float>(body + 4 + index * partStride);
        if (!std::isfinite(health) || health < 0.f || health > std::max(maximum, 100.f))
            return false;
    }
    for (size_t offset = 0; offset < snapshot.stats.size(); offset += sizeof(float)) {
        if (!std::isfinite(read<float>(snapshot.stats.data() + offset)))
            return false;
    }
    const auto* skills = snapshot.skills.data();
    if (skills[professionOffset] >= read<int64_t>(image + professionCountRva))
        return false;
    for (size_t index = 0; index < perkCount; ++index) {
        if (skills[levelOffset + index] > 20 || read<int64_t>(skills + index * sizeof(int64_t)) < 0)
            return false;
    }
    return true;
}

struct CharacterFrame {
    const unsigned char* image;
    unsigned char* body;
    void* context;
};

struct LocalFrame {
    const unsigned char* image;
    void* context;
    uint64_t revision;
    bool writable;
};
thread_local LocalFrame localFrame{};

CharacterFrame ef4Character(jlong world, jlong id, bool writable = false) noexcept
{
    if (!ef4Layout())
        return {};
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world), writable);
    auto* body = !image || !context ? nullptr : id == 0 ? const_cast<unsigned char*>(image + ef4PlayerRva) :
        nativeSurvivorBody(static_cast<uint64_t>(world), id, writable);
    return {image, body, context};
}

CharacterFrame character(jlong world, jlong id, bool writable = false) noexcept
{
    if (ef4Layout())
        return ef4Character(world, id, writable);
    if (!localFrame.image || !localFrame.context || id != 0 ||
        static_cast<uint64_t>(world) != localFrame.revision || worldSaveState().revision != localFrame.revision ||
        (writable && !localFrame.writable))
        return {};
    const auto player = eightELayout() ? familyPlayerRva.current() : fiveAcLayout() ? fiveAcPlayerRva : deb8PlayerRva;
    return {localFrame.image, const_cast<unsigned char*>(localFrame.image + player), localFrame.context};
}

size_t statOffset(int field) noexcept
{
    if (field < 0 || static_cast<size_t>(field) >= std::size(liveStatOffsets))
        return 0;
    return liveStatOffsets[field] - ((bridgeLayout() || eightELayout()) && field < firstBodyStat ? 8 : 0);
}

jfloat JNICALL statRead(JNIEnv*, jclass, jlong world, jlong id, jint field) noexcept
{
    return readNativeCharacterStat(character(world, id).body, field);
}

jboolean JNICALL statWrite(JNIEnv*, jclass, jlong world, jlong id, jint field, jfloat value) noexcept
{
    return writeNativeCharacterStat(character(world, id, true).body, field, value) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL eat(JNIEnv*, jclass, jlong world, jlong id, jint item, jfloat fraction) noexcept
{
    const auto owner = character(world, id, true);
    if (!owner.body || id != 0 || !fiveAcLayout())
        return JNI_FALSE;

    constexpr std::array fields{1, 2, 4, 5}; // Hunger, thirst, boredom, unhappiness.
    constexpr std::array maximum{1.f, 1.f, 100.f, 100.f};
    std::array<float, fields.size()> previous{};
    std::array<double, static_cast<size_t>(NutritionField::Weight)> nutrition{};
    for (size_t index = 0; index < fields.size(); ++index) {
        previous[index] = readNativeCharacterStat(owner.body, fields[index]);
        if (!std::isfinite(previous[index]))
            return JNI_FALSE;
    }
    for (size_t index = 0; index < nutrition.size(); ++index) {
        nutrition[index] = readNativeNutrition(owner.body, static_cast<NutritionField>(index));
        if (!std::isfinite(nutrition[index]))
            return JNI_FALSE;
    }

    const auto portion = nativeInventoryEat(owner.image, owner.context, static_cast<uint32_t>(item),
        nativePlayerInventory(owner.image), fraction);
    if (!portion)
        return JNI_FALSE;
    const std::array changes{portion->hunger, portion->thirst, portion->boredom, portion->unhappiness};
    for (size_t index = 0; index < fields.size(); ++index)
        writeNativeCharacterStat(owner.body, fields[index], std::clamp(previous[index] + changes[index], 0.f, maximum[index]));
    for (size_t index = 0; index < nutrition.size(); ++index)
        writeNativeNutrition(owner.body, static_cast<NutritionField>(index), nutrition[index] + portion->nutrition[index]);
    return JNI_TRUE;
}

jdouble JNICALL nutritionRead(JNIEnv*, jclass, jlong world, jint field) noexcept
{
    return readNativeNutrition(character(world, 0).body, static_cast<NutritionField>(field));
}

jboolean JNICALL nutritionWrite(JNIEnv*, jclass, jlong world, jint field, jdouble value) noexcept
{
    return writeNativeNutrition(character(world, 0, true).body, static_cast<NutritionField>(field), value)
        ? JNI_TRUE : JNI_FALSE;
}

uint8_t skill(JNIEnv* env, jstring name) noexcept
{
    try {
        return name ? nativeSkillId(luaString(env, name)) : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

jint JNICALL skillLevel(JNIEnv* env, jclass, jlong world, jlong id, jstring name) noexcept
{
    const auto index = skill(env, name);
    if (eightELayout()) {
        const auto level = readEightESkillLevel(character(world, id).body, index);
        return level ? *level : -1;
    }
    const auto owner = ef4Character(world, id);
    return owner.body && index ? owner.body[skillsOffset + levelOffset + index] : -1;
}

jfloat JNICALL skillXp(JNIEnv* env, jclass, jlong world, jlong id, jstring name) noexcept
{
    const auto index = skill(env, name);
    if (eightELayout()) {
        const auto xp = readEightESkillXp(character(world, id).body, index);
        return xp ? static_cast<float>(*xp) : std::numeric_limits<float>::quiet_NaN();
    }
    const auto owner = ef4Character(world, id);
    return owner.body && index ? static_cast<float>(read<int64_t>(owner.body + skillsOffset + index * sizeof(int64_t))) :
        std::numeric_limits<float>::quiet_NaN();
}

int64_t eightELevelThreshold(const unsigned char* image, uint8_t id, int level) noexcept
{
    const auto* definition = image + familySkillDefinitionsRva.current() + id * eightESkillDefinitionSize;
    int64_t xp = 0;
    for (int index = 0; index < std::clamp(level, 0, skillMaxLevel); ++index) {
        const auto cost = read<int64_t>(definition + index * sizeof(int64_t));
        if (cost < 0 || cost > INT64_MAX - xp)
            return -1;
        xp += cost;
    }
    return xp;
}

jboolean JNICALL setSkillLevel(JNIEnv* env, jclass, jlong world, jlong id, jstring name, jint level) noexcept
{
    const auto index = skill(env, name);
    const bool eightE = eightELayout();
    const auto owner = eightE ? character(world, id, true) : ef4Character(world, id, true);
    if (!owner.body || !index || index >= perkCount || level < 0 || level > skillMaxLevel)
        return JNI_FALSE;
    using Threshold = int64_t (*)(uint8_t, int64_t, void*);
    const auto threshold = [&](int target) {
        return eightE ? eightELevelThreshold(owner.image, index, target) :
            reinterpret_cast<Threshold>(owner.image + levelThresholdRva)(index, target, owner.context);
    };
    const auto xp = threshold(level);
    const auto upper = threshold(level + 1);
    if (xp < 0 || upper < xp)
        return JNI_FALSE;
    auto* skills = owner.body + (eightE ? eightESkillsOffset : skillsOffset);
    auto* current = skills + index * sizeof(int64_t);
    const auto adjusted = std::clamp(read<int64_t>(current), xp, std::max(xp, upper - 1));
    std::memcpy(current, &adjusted, sizeof(adjusted));
    skills[levelOffset + index] = static_cast<uint8_t>(level);
    if (eightE) {
        using PhysicalTraits = void (*)(unsigned char*, unsigned, void*);
        reinterpret_cast<PhysicalTraits>(owner.image + familySkillPhysicalTraitsRva.current())(owner.body,
            0x100u | index, owner.context);
        const auto version = read<uint32_t>(skills + skillVersionOffset) + 1u;
        std::memcpy(skills + skillVersionOffset, &version, sizeof(version));
    }
    return JNI_TRUE;
}

jboolean JNICALL addSkillXp(JNIEnv* env, jclass, jlong world, jlong id, jstring name, jfloat xp,
    jboolean multiplier) noexcept
{
    const auto index = skill(env, name);
    if (eightELayout()) {
        const auto owner = character(world, id, true);
        return awardEightESkillXp(owner.image, owner.body, owner.context, index, xp, multiplier == JNI_TRUE);
    }
    const auto owner = ef4Character(world, id, true);
    if (!owner.body || !index || !std::isfinite(xp) || std::abs(xp) >= static_cast<float>(INT32_MAX))
        return JNI_FALSE;
    using Award = void (*)(unsigned char*, unsigned, float, bool, void*);
    reinterpret_cast<Award>(owner.image + awardXpRva)(owner.body, 0x100u | index, xp,
        multiplier == JNI_TRUE, owner.context);
    return JNI_TRUE;
}

jint JNICALL moodleLevel(JNIEnv*, jclass, jlong world, jlong id, jint index) noexcept
{
    const auto owner = character(world, id);
    return readNativeMoodleLevel(owner.image, owner.body, owner.context, index);
}
}

int readNativeMoodleLevel(const unsigned char* image, const unsigned char* actor,
    void* context, int index) noexcept
{
    if (!image || !actor || !context || index < 0 || index > nativeDeathMoodle)
        return 0;
    if (index == nativeDeathMoodle)
        return actor[ef4PlayerDeadOffset] ? 4 : 0;
    const auto rva = eightELayout() ? familyMoodleLevelRva.current() : f95Layout() ? f95MoodleLevelRva : fiveAcLayout() ? fiveAcMoodleLevelRva :
        deb8Layout() ? deb8MoodleLevelRva : ef4Layout() ? ef4MoodleLevelRva : 0;
    if (!rva)
        return 0;
    using Level = int64_t (*)(const unsigned char*, uint8_t, void*);
    return static_cast<int>(std::clamp(reinterpret_cast<Level>(image + rva)(actor,
        static_cast<uint8_t>(index), context), int64_t{0}, int64_t{4}));
}

std::optional<uint8_t> readEightESkillLevel(const unsigned char* actor, uint8_t id) noexcept
{
    if (!eightELayout() || !actor || !id || id >= perkCount)
        return std::nullopt;
    return actor[eightESkillsOffset + levelOffset + id];
}

std::optional<int64_t> readEightESkillXp(const unsigned char* actor, uint8_t id) noexcept
{
    if (!eightELayout() || !actor || !id || id >= perkCount)
        return std::nullopt;
    return read<int64_t>(actor + eightESkillsOffset + id * sizeof(int64_t));
}

bool awardEightESkillXp(const unsigned char* image, unsigned char* actor, void* context,
    uint8_t id, float xp, bool multiplier) noexcept
{
    if (!eightELayout() || !image || actor != image + familyPlayerRva.current() || !context || !id || id >= perkCount ||
        networkRole() != NetworkRole::Standalone || !std::isfinite(xp) || std::abs(xp) >= static_cast<float>(INT32_MAX))
        return false;
    using Award = void (*)(unsigned char*, unsigned, float, bool, void*);
    reinterpret_cast<Award>(image + familyAwardXpRva.current())(actor, 0x100u | id, xp, multiplier, context);
    return true;
}

float readNativeCharacterStat(const unsigned char* actor, int field) noexcept
{
    const auto offset = statOffset(field);
    return actor && offset ? read<float>(actor + offset) : std::numeric_limits<float>::quiet_NaN();
}

bool writeNativeCharacterStat(unsigned char* actor, int field, float value) noexcept
{
    const auto offset = statOffset(field);
    if (!actor || !offset || field == temperatureStat || !std::isfinite(value))
        return false;
    std::memcpy(actor + offset, &value, sizeof(value));
    return true;
}

// On the 8e/d4 layout Stats.smoke_time immediately follows Stats.nicotine.
// It isn't a CharacterStat and must not renumber the Java stat ordinals.
float nativeSmokeTime(const unsigned char* actor) noexcept
{
    return eightELayout() && actor ? read<float>(actor + statOffset(11) + sizeof(float))
        : std::numeric_limits<float>::quiet_NaN();
}

bool setNativeSmokeTime(unsigned char* actor, float value) noexcept
{
    if (!eightELayout() || !actor || !std::isfinite(value) || value < 0 || value > 10) return false;
    std::memcpy(actor + statOffset(11) + sizeof(float), &value, sizeof(value));
    return true;
}

double readNativeNutrition(const unsigned char* player, NutritionField field) noexcept
{
    if (!player || field < NutritionField::Calories || field >= NutritionField::Count)
        return std::numeric_limits<double>::quiet_NaN();
    const auto* nutrition = player + ((bridgeLayout() || eightELayout()) ? deb8NutritionOffset : nutritionOffset);
    if (field == NutritionField::Weight)
        return read<double>(nutrition + 16);
    if (field < NutritionField::Weight)
        return read<float>(nutrition + static_cast<size_t>(field) * sizeof(float));
    return nutrition[24 + static_cast<size_t>(field) - static_cast<size_t>(NutritionField::Gain)] != 0;
}

bool writeNativeNutrition(unsigned char* player, NutritionField field, double value) noexcept
{
    if (!player || !std::isfinite(value) || field < NutritionField::Calories || field >= NutritionField::Count)
        return false;
    auto* nutrition = player + ((bridgeLayout() || eightELayout()) ? deb8NutritionOffset : nutritionOffset);
    if (field == NutritionField::Weight) {
        const auto weight = std::max(35.0, value);
        std::memcpy(nutrition + 16, &weight, sizeof(weight));
    } else if (field < NutritionField::Weight) {
        const auto amount = static_cast<float>(field == NutritionField::Calories ?
            std::clamp(value, -2200.0, 3700.0) : std::clamp(value, -500.0, 1000.0));
        std::memcpy(nutrition + static_cast<size_t>(field) * sizeof(float), &amount, sizeof(amount));
    } else {
        nutrition[24 + static_cast<size_t>(field) - static_cast<size_t>(NutritionField::Gain)] = value != 0.0;
    }
    return true;
}

NativePlayerVitalsFrame::NativePlayerVitalsFrame(const unsigned char* image, void* context, bool writable) noexcept
    : previousImage(localFrame.image), previousContext(localFrame.context),
      previousRevision(localFrame.revision), previousWritable(localFrame.writable)
{
    if (bridgeLayout() || eightELayout())
        localFrame = {image, context, worldSaveState().revision, writable};
}

NativePlayerVitalsFrame::~NativePlayerVitalsFrame()
{
    localFrame = {previousImage, previousContext, previousRevision, previousWritable};
}

void* nativePlayerVitalsContext(uint64_t world, bool writable) noexcept
{
    if (!localFrame.image || world != localFrame.revision || world != worldSaveState().revision ||
        (writable && !localFrame.writable))
        return nullptr;
    return localFrame.context;
}

std::string captureSurvivorState(const unsigned char* actor)
{
    Snapshot snapshot{};
    snapshot.version = signature;
    std::memcpy(snapshot.body.data(), actor + nativeBodyDamageOffset, snapshot.body.size());
    std::memcpy(snapshot.stats.data(), actor + statsOffset, snapshot.stats.size());
    std::memcpy(snapshot.nutrition.data(), actor + nutritionOffset, snapshot.nutrition.size());
    std::memcpy(snapshot.skills.data(), actor + skillsOffset, snapshot.skills.size());
    std::memcpy(snapshot.flags.data(), actor + flagsOffset, snapshot.flags.size());
    return {reinterpret_cast<const char*>(&snapshot), sizeof(snapshot)};
}

bool restoreSurvivorState(const unsigned char* image, unsigned char* actor, void* context,
    std::string_view payload) noexcept
{
    if (!image || !actor || !context || payload.size() != sizeof(Snapshot))
        return false;
    Snapshot snapshot{};
    std::memcpy(&snapshot, payload.data(), sizeof(snapshot));
    if (!valid(snapshot, image))
        return false;

    std::memcpy(actor + nativeBodyDamageOffset, snapshot.body.data(), snapshot.body.size());
    std::memcpy(actor + statsOffset, snapshot.stats.data(), snapshot.stats.size());
    std::memcpy(actor + nutritionOffset, snapshot.nutrition.data(), snapshot.nutrition.size());
    std::memcpy(actor + skillsOffset, snapshot.skills.data(), snapshot.skills.size());
    std::memcpy(actor + flagsOffset, snapshot.flags.data(), snapshot.flags.size());
    using Recompute = void (*)(unsigned char*, void*);
    reinterpret_cast<Recompute>(image + recomputeBodyHealthRva)(actor + nativeBodyDamageOffset, context);
    return true;
}

bool bindNativeCharacterVitals(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeCharacterVitals");
    if (!type)
        return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("read"), const_cast<char*>("(JJI)F"), reinterpret_cast<void*>(statRead)},
        {const_cast<char*>("write"), const_cast<char*>("(JJIF)Z"), reinterpret_cast<void*>(statWrite)},
        {const_cast<char*>("eat"), const_cast<char*>("(JJIF)Z"), reinterpret_cast<void*>(eat)},
        {const_cast<char*>("readNutrition"), const_cast<char*>("(JI)D"), reinterpret_cast<void*>(nutritionRead)},
        {const_cast<char*>("writeNutrition"), const_cast<char*>("(JID)Z"), reinterpret_cast<void*>(nutritionWrite)},
        {const_cast<char*>("level"), const_cast<char*>("(JJLjava/lang/String;)I"), reinterpret_cast<void*>(skillLevel)},
        {const_cast<char*>("xp"), const_cast<char*>("(JJLjava/lang/String;)F"), reinterpret_cast<void*>(skillXp)},
        {const_cast<char*>("setLevel"), const_cast<char*>("(JJLjava/lang/String;I)Z"), reinterpret_cast<void*>(setSkillLevel)},
        {const_cast<char*>("award"), const_cast<char*>("(JJLjava/lang/String;FZ)Z"), reinterpret_cast<void*>(addSkillXp)},
        {const_cast<char*>("moodle"), const_cast<char*>("(JJI)I"), reinterpret_cast<void*>(moodleLevel)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}
}
