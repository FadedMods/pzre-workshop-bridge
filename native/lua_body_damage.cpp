#include "item_definition.hpp"
#include "lua_body_damage.hpp"
#include "actor_status.hpp"
#include "java_values.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_state.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <mutex>

namespace pzre {
namespace {
constexpr size_t partsOffset = 0x04;
constexpr size_t partStride = 0x6c;
constexpr size_t partMaxOffset = 0x730;
constexpr int partCount = 17;
constexpr int bodyIndex = -1;
constexpr float unavailable = std::numeric_limits<float>::quiet_NaN();

struct BodyLayout {
    uintptr_t playerBody;
    uintptr_t definitions;
    uintptr_t findDefinition;
    uintptr_t partPain;
    uintptr_t additionalPain;
    uintptr_t recomputeHealth;
    uintptr_t reduceHealth;
    uintptr_t clothingCoverage;
    uintptr_t clothingWetness;
    uintptr_t stepIllness;
    uintptr_t coldRisk;
    uintptr_t stepThermal;
    uintptr_t stepMetabolicRate;
};

// The mapped builds retain the same Body_Damage and Body_Part_State field layouts.
constexpr BodyLayout ef4Body{
    ef4PlayerRva + nativeBodyDamageOffset, 0x290b7b8, 0x5a0d00, 0x2a9c70, 0x2a7880,
    0x2a58b0, 0x2a79e0, 0x204840, 0x2116d0, 0x524770, 0x20f350, 0x1fcb90, 0x201c10
};
constexpr BodyLayout deb8Body{
    deb8PlayerRva + nativeBodyDamageOffset, 0x29250d8, 0x1e1970, 0x160000, 0x15dc10,
    0x15bc40, 0x15dd70, 0x6976f0, 0x6a4580, 0x3ae2e0, 0x6a2200, 0x68fa40, 0x694ac0
};
constexpr BodyLayout fiveAcBody{
    fiveAcPlayerRva + nativeBodyDamageOffset, 0xc12ff0, 0x5b1210, 0x3f3fd0, 0x3f1be0,
    0x3efc10, 0x3f1d40, 0xa4f70, 0xb1fe0, 0x1322a0, 0xaee50, 0x9d2c0, 0xa1f70
};
constexpr BodyLayout f95Body{
    f95PlayerRva + nativeBodyDamageOffset, 0xe785d8, 0x35fad0, 0x487e50, 0x485a60,
    0x483a90, 0x485bc0, 0x2e8280, 0x2f5110, 0x6ef2b0, 0x2f2d90, 0x2e05d0, 0x2e5650
};
constexpr BodyLayout eightEBody{
    familyPlayerRva.eightE + nativeBodyDamageOffset, 0x2c2cb20, 0x65a770, 0x3c10a0, 0x3becb0,
    0x3bcce0, 0x3bee10, 0x3da960, 0x3e74c0, 0x6fd400, 0x3e4790, 0x3d2cb0, 0x3d7960
};
constexpr BodyLayout d4Body{
    familyPlayerRva.d4 + nativeBodyDamageOffset, 0x294b3e0, 0x2f3ab0, 0x396050, 0x393c60,
    0x391c90, 0x393dc0, 0x67b750, 0x6882b0, 0xdfb10, 0x685580, 0x673aa0, 0x678750
};
constexpr BodyLayout a56Body{
    familyPlayerRva.a56 + nativeBodyDamageOffset, 0xf15080, 0x48c690, 0x28cff0, 0x28aaa0,
    0x288ad0, 0x28ac00, 0x634bc0, 0x641720, 0x5967b0, 0x63e9f0, 0x62cef0, 0x631bc0
};
constexpr BodyLayout b1Body{
    familyPlayerRva.b1 + nativeBodyDamageOffset, 0x2bf5470, 0x2a7910, 0x1047e0, 0x102290,
    0x1002c0, 0x1023f0, 0x732700, 0x73f270, 0x6f5650, 0x73c590, 0x72aa40, 0x72f710
};
constexpr BodyLayout c7Body{
    familyPlayerRva.c7 + nativeBodyDamageOffset, 0x2c70f50, 0x19eaa0, 0x615b90, 0x613640,
    0x611670, 0x6137a0, 0x278e80, 0x287e10, 0x1e9250, 0x2851e0, 0x270330, 0x275990
};

const BodyLayout& bodyLayout() noexcept
{
    if (eightELayout())
        return pzre::c7Layout() ? c7Body : pzre::b1Layout() ? b1Body : pzre::a56Layout() ? a56Body : pzre::d4Layout() ? d4Body : eightEBody;
    if (f95Layout())
        return f95Body;
    if (fiveAcLayout())
        return fiveAcBody;
    return deb8Layout() ? deb8Body : ef4Body;
}

constexpr char damageClass[] = "pzre.BodyDamage";
constexpr char partClass[] = "pzre.BodyPart";
constexpr char listClass[] = "pzre.BodyParts";
constexpr char regulatorClass[] = "pzre.Thermoregulator";
constexpr char thermalNodeClass[] = "pzre.ThermalNode";
char bindingKey;
char damageCacheKey;

struct Handle { int64_t generation; int index; };

struct Name { const char* name; const char* textKey; };

constexpr Name names[] = {
    {"Hand_L", "IGUI_health_Left_Hand"}, {"Hand_R", "IGUI_health_Right_Hand"},
    {"ForeArm_L", "IGUI_health_Left_Forearm"}, {"ForeArm_R", "IGUI_health_Right_Forearm"},
    {"UpperArm_L", "IGUI_health_Left_Upper_Arm"}, {"UpperArm_R", "IGUI_health_Right_Upper_Arm"},
    {"Torso_Upper", "IGUI_health_Upper_Torso"}, {"Torso_Lower", "IGUI_health_Lower_Torso"},
    {"Head", "IGUI_health_Head"}, {"Neck", "IGUI_health_Neck"}, {"Groin", "IGUI_health_Groin"},
    {"UpperLeg_L", "IGUI_health_Left_Thigh"}, {"UpperLeg_R", "IGUI_health_Right_Thigh"},
    {"LowerLeg_L", "IGUI_health_Left_Shin"}, {"LowerLeg_R", "IGUI_health_Right_Shin"},
    {"Foot_L", "IGUI_health_Left_Foot"}, {"Foot_R", "IGUI_health_Right_Foot"},
    {"Back", "IGUI_health_Back"}, {"MAX", "IGUI_health_Unknown_Body_Part"},
};

// Stock B42.22.2 BodyPartType scales. The rows follow the medical enum.
constexpr float modifiers[partCount + 1][8] = {
    {0.5f, 0.1f, 0.2f, 0.01f, 0.8f, 0.35f, 1.f, 0.05f},
    {0.5f, 0.1f, 0.2f, 0.01f, 0.8f, 0.35f, 1.f, 0.05f},
    {0.6f, 0.2f, 0.3f, 0.035f, 0.6f, 0.3f, 0.6f, 0.1f},
    {0.6f, 0.2f, 0.3f, 0.035f, 0.6f, 0.3f, 0.6f, 0.1f},
    {0.6f, 0.3f, 0.4f, 0.045f, 0.3f, 0.25f, 0.4f, 0.1f},
    {0.6f, 0.3f, 0.4f, 0.045f, 0.3f, 0.25f, 0.4f, 0.1f},
    {0.7f, 0.35f, 0.5f, 0.18f, 0.f, 0.2f, 0.2f, 0.05f},
    {0.78f, 0.4f, 0.9f, 0.12f, 0.05f, 0.25f, 0.1f, 0.05f},
    {0.8f, 0.6f, 1.f, 0.08f, 0.05f, 0.05f, 0.4f, 0.25f},
    {0.8f, 0.7f, 1.5f, 0.02f, 0.02f, 0.1f, 0.05f, 0.05f},
    {0.7f, 0.4f, 0.5f, 0.06f, 0.3f, 0.3f, 0.05f, 0.15f},
    {0.7f, 0.3f, 0.4f, 0.09f, 0.45f, 0.55f, 0.1f, 0.4f},
    {0.7f, 0.3f, 0.4f, 0.09f, 0.45f, 0.55f, 0.1f, 0.4f},
    {0.6f, 0.2f, 0.3f, 0.07f, 0.75f, 0.75f, 0.1f, 0.6f},
    {0.6f, 0.2f, 0.3f, 0.07f, 0.75f, 0.75f, 0.1f, 0.6f},
    {0.5f, 0.2f, 0.2f, 0.02f, 1.f, 1.f, 0.1f, 1.f},
    {0.5f, 0.2f, 0.2f, 0.02f, 1.f, 1.f, 0.1f, 1.f},
    {1.f, 1.f, 1.f, 0.001f, 0.f, 1.f, 0.f, 0.f},
};

struct PartEnum {
    const char* global;
    const char* metatable;
    int max;
    bool blood;

    constexpr int nameIndex(int value) const noexcept { return value == max ? partCount + 1 : value; }
};

constexpr PartEnum medical{"BodyPartType", "pzre.BodyPartType", partCount, false};
constexpr PartEnum blood{"BloodBodyPartType", "pzre.BloodBodyPartType", partCount + 1, true};

enum BodyField {
    PartHealth, ScratchTime, CutTime, BiteTime, BleedingTime, BandageLife, AlcoholLevel,
    DeepWoundTime, StitchTime, FractureTime, SplintFactor, AdditionalPain, WoundInfectionLevel,
    BurnTime, LastBurnWash, Stiffness, Plantain, Comfrey, Garlic, PartPain, AdditionalPainWithStiffness,
    Scratched, Cut, Bitten, Bleeding, Bandaged, InfectedWound, PartInfected, Glass, DeepWounded,
    Stitched, Splint, Burnt, NeedBurnWash, HasInjury, DirtyBandage,
    OverallHealth, InfectionLevel, BodyInfected, FoodSickness, HealthFromFoodTimer, Wetness,
    CatchCold, HasCold, ColdStrength, ColdReduction, FieldCount,
};

enum class Kind { Number, NormalizedHealth, TotalPain, PainWithStiffness, Flag, Positive, NonPositive, Injured };
struct Field { uint16_t offset; Kind kind; uint8_t mask = 0xff; };

// Selectors are shared with the Java facade. The fields after DirtyBandage are in Body_Damage.
constexpr Field fields[] = {
    {0x00, Kind::NormalizedHealth}, {0x08, Kind::Number}, {0x0c, Kind::Number}, {0x10, Kind::Number},
    {0x14, Kind::Number}, {0x1c, Kind::Number}, {0x24, Kind::Number}, {0x2c, Kind::Number},
    {0x34, Kind::Number}, {0x38, Kind::Number}, {0x3c, Kind::Number}, {0x44, Kind::Number},
    {0x4c, Kind::Number}, {0x50, Kind::Number}, {0x58, Kind::Number}, {0x5c, Kind::Number},
    {0x60, Kind::Number}, {0x64, Kind::Number}, {0x68, Kind::Number}, {0, Kind::TotalPain}, {0, Kind::PainWithStiffness},
    {0x04, Kind::Flag, 1}, {0x04, Kind::Flag, 2}, {0x04, Kind::Flag, 4}, {0x14, Kind::Positive},
    {0x18, Kind::Flag}, {0x29, Kind::Flag}, {0x05, Kind::Flag}, {0x30, Kind::Flag}, {0x2c, Kind::Positive},
    {0x34, Kind::Positive}, {0x3c, Kind::Positive}, {0x50, Kind::Positive}, {0x54, Kind::Flag},
    {0, Kind::Injured}, {0x1c, Kind::NonPositive}, {0x738, Kind::Number}, {0x74c, Kind::Number},
    {0x73c, Kind::Flag}, {0xaa4, Kind::Number}, {0x750, Kind::Number}, {nativeThermoOffset + 0x300, Kind::Number},
    {nativeThermoOffset + 0x304, Kind::Number}, {nativeThermoOffset + 0x308, Kind::Flag},
    {nativeThermoOffset + 0x30c, Kind::Number}, {nativeThermoOffset + 0x310, Kind::Number},
};
static_assert(std::size(fields) == static_cast<size_t>(FieldCount));
static_assert(partsOffset + partCount * partStride == partMaxOffset);

enum RegulatorField {
    CoreTemperature, SetPoint, MetabolicRate, MetabolicTarget, MetabolicRateReal,
    AirTemperature, WindTemperature, CoreHeatDelta, CoreRate, BodyHeatDelta, ThermalDamage, RegulatorFieldCount
};
enum ThermalNodeField {
    NodeTemperature, SkinTemperature, HeatDelta, PrimaryDelta, SecondaryDelta, Insulation, WindResistance,
    ClothingWetness, BodyWetness, BodyResponse, ThermalNodeFieldCount
};
constexpr size_t regulatorOffsets[]{
    nativeCoreTemperatureOffset - nativeThermoOffset, 0, 4, 8, 12, 692, 696, 632, 656, 628, 664
};
constexpr size_t thermalNodesOffset = 16;
constexpr size_t thermalNodeStride = 36;
constexpr size_t bodyWetnessOffset = 700;
constexpr size_t thermalSnapshotSize = 0x314;
constexpr size_t sicknessOffset = nativeThermoOffset + thermalSnapshotSize;
constexpr float insulationScale[]{
    1.f, 1.f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 1.f, 0.5f, 0.5f,
    0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
};
static_assert(std::size(regulatorOffsets) == RegulatorFieldCount);
static_assert(std::size(insulationScale) == partCount);

std::mutex javaMutex;
alignas(float) std::array<unsigned char, nativeBodyDamageSize> javaBody;
std::array<std::string, std::size(names)> displayNames;
uint64_t javaRevision = 0;
const unsigned char* javaImage = nullptr;
const ItemEdits* javaItems = nullptr;
DWORD javaThread = 0;

template<typename T>
T read(const unsigned char* address) noexcept
{
    T value;
    std::memcpy(&value, address, sizeof value);
    return value;
}

float readFloat(const unsigned char* address) noexcept
{
    return read<float>(address);
}

float regulatorValue(const unsigned char* regulator, int field, bool forUi) noexcept
{
    if (field < 0 || field >= RegulatorFieldCount)
        return unavailable;
    const float value = readFloat(regulator + regulatorOffsets[field]);
    if (!forUi)
        return value;
    if (field == CoreTemperature) {
        const float temperature = std::clamp(value, 20.f, 42.f);
        return temperature < 37.f ? (temperature - 20.f) / 34.f : 0.5f + (temperature - 37.f) / 10.f;
    }
    if (field == MetabolicRateReal) {
        const float rate = std::clamp(value, 0.f, 10.3f);
        return rate < 1.5f ? rate / 3.f : 0.5f + (rate - 1.5f) / 17.6f;
    }
    return unavailable;
}

float thermalNodeValue(const unsigned char* regulator, int index, int field, bool forUi) noexcept
{
    if (index < 0 || index >= partCount || field < 0 || field >= ThermalNodeFieldCount)
        return unavailable;
    const auto part = static_cast<size_t>(index);
    const auto* node = regulator + thermalNodesOffset + part * thermalNodeStride;
    if (field == BodyWetness)
        return std::clamp(readFloat(regulator + bodyWetnessOffset + part * sizeof(float)) * 0.01f, 0.f, 1.f);
    const float value = field == BodyResponse ?
        (readFloat(node + PrimaryDelta * sizeof(float)) + readFloat(node + SecondaryDelta * sizeof(float))) * 0.5f :
        readFloat(node + static_cast<size_t>(field) * sizeof(float));
    if (!forUi)
        return value;
    switch (field) {
    case SkinTemperature: {
        const float temperature = std::clamp(value, 20.f, 42.f);
        return temperature < 33.f ? (temperature - 20.f) / 26.f : 0.5f + (temperature - 33.f) / 9.f;
    }
    case HeatDelta:
        return std::clamp((value * 0.2f + 1.f) * 0.5f, 0.f, 1.f);
    case PrimaryDelta: case SecondaryDelta: case BodyResponse:
        return std::clamp((value + 1.f) * 0.5f, 0.f, 1.f);
    case Insulation: case WindResistance:
        return std::clamp(value * insulationScale[part], 0.f, 1.f);
    case ClothingWetness:
        return std::clamp(value, 0.f, 1.f);
    default:
        return unavailable;
    }
}

float thermalValue(const unsigned char* body, int node, int field, bool forUi) noexcept
{
    const auto* regulator = body + nativeThermoOffset;
    return node == bodyIndex ? regulatorValue(regulator, field, forUi) :
        thermalNodeValue(regulator, node, field, forUi);
}

template<typename T>
void write(unsigned char* address, T value) noexcept
{
    std::memcpy(address, &value, sizeof value);
}

const unsigned char* playerBody(const unsigned char* image) noexcept
{
    if (!image || (!ef4Layout() && !bridgeLayout() && !f95Layout() && !eightELayout()))
        return nullptr;
    const auto* body = image + bodyLayout().playerBody;
    if (!readable(body, nativeBodyDamageSize))
        return nullptr;
    const float maximum = readFloat(body + partMaxOffset);
    return std::isfinite(maximum) && maximum > 0.f ? body : nullptr;
}

size_t partOffset(int index) noexcept
{
    return partsOffset + static_cast<size_t>(index) * partStride;
}

float bodyValue(const unsigned char* image, const unsigned char* body, int index, BodyField property) noexcept
{
    const auto* row = index == bodyIndex ? body : body + partOffset(index);
    const Field& field = fields[property];
    const auto* address = row + field.offset;
    // Stock bandages hide these flags while their underlying injury timers continue.
    const bool covered = index != bodyIndex && row[0x18] != 0;
    if (covered && (property == Scratched || property == Cut || property == Bitten ||
        property == Bleeding || property == DeepWounded || property == Stitched))
        return 0.f;
    switch (field.kind) {
    case Kind::Number: return readFloat(address);
    case Kind::NormalizedHealth:
        return std::clamp(readFloat(address) / readFloat(body + partMaxOffset) * 100.f, 0.f, 100.f);
    case Kind::TotalPain:
    case Kind::PainWithStiffness: {
        using Pain = float (*)(const unsigned char*);
        const auto& layout = bodyLayout();
        const auto rva = field.kind == Kind::TotalPain ? layout.partPain : layout.additionalPain;
        return reinterpret_cast<Pain>(image + rva)(row);
    }
    case Kind::Flag: return (*address & field.mask) != 0;
    case Kind::Positive: return readFloat(address) > 0.f;
    case Kind::NonPositive: return readFloat(address) <= 0.f;
    case Kind::Injured: {
        constexpr size_t injuries[] = {0x08, 0x0c, 0x10, 0x38, 0x50};
        if (!covered && ((row[0x04] & 5) != 0 || readFloat(row + 0x14) > 0.f || readFloat(row + 0x2c) > 0.f))
            return 1.f;
        return std::any_of(std::begin(injuries), std::end(injuries),
            [row](size_t offset) { return readFloat(row + offset) > 0.f; });
    }
    }
    return unavailable;
}

unsigned char* writablePart(const unsigned char* body, int index) noexcept
{
    if (networkRole() != NetworkRole::Standalone || body[ef4PlayerDeadOffset - nativeBodyDamageOffset] != 0)
        return nullptr;
    auto* row = const_cast<unsigned char*>(body) + partOffset(index);
    return readable(row, partStride, true) ? row : nullptr;
}

void copyPartToJava(const unsigned char* body, int index, const unsigned char* row) noexcept
{
    const std::lock_guard lock(javaMutex);
    if (javaImage && javaImage + bodyLayout().playerBody == body)
        std::memcpy(javaBody.data() + partOffset(index), row, partStride);
}

bool editField(unsigned char* row, BodyField property, float value, bool add = false) noexcept
{
    if (!std::isfinite(value) || (add && property != Stiffness))
        return false;
    auto* address = row + fields[property].offset;
    switch (property) {
    case ScratchTime:
    case CutTime:
        value = std::min(100.f, value);
        break;
    case Stiffness:
        if (add) {
            const float current = readFloat(address);
            if (!std::isfinite(current))
                return false;
            value += current;
        }
        [[fallthrough]];
    case Plantain:
    case Comfrey:
    case Garlic:
        value = std::clamp(value, 0.f, 100.f);
        break;
    case DeepWoundTime:
    case StitchTime:
    case SplintFactor:
        // Stock also stores a separate presence flag. The native timer/factor is the flag.
        if ((readFloat(address) > 0.f) != (value > 0.f))
            return false;
        break;
    case BandageLife:
        if (value <= 0.f)
            row[0x19] = 0;
        break;
    case WoundInfectionLevel:
        row[0x29] = value > 0.f;
        value = std::max(-2.f, value);
        break;
    case Glass:
    case InfectedWound:
        *address = value != 0.f;
        return true;
    case NeedBurnWash:
        if (*address && value == 0.f)
            write(row + 0x58, readFloat(row + 0x50));
        *address = value != 0.f;
        return true;
    case BiteTime:
    case BleedingTime:
    case AlcoholLevel:
    case FractureTime:
    case AdditionalPain:
    case BurnTime:
    case LastBurnWash:
        break;
    default:
        return false;
    }
    write(address, value);
    return true;
}

struct OdinString { const char* data; int64_t size; };
struct DefinitionTable { const unsigned char* data; int64_t size; };

std::optional<uint16_t> careDefinition(const unsigned char* image, const ItemEdits& items,
    std::string_view fullType) noexcept
{
    if (fullType.empty())
        return uint16_t{0};
    const auto name = items.name(fullType);
    if (!name)
        return std::nullopt;
    const OdinString lookup{name->data(), static_cast<int64_t>(name->size())};
    using FindDefinition = uint32_t (*)(const OdinString*);
    const auto& layout = bodyLayout();
    const auto result = reinterpret_cast<FindDefinition>(image + layout.findDefinition)(&lookup);
    const auto index = result & 0xffff;
    const auto table = read<DefinitionTable>(image + layout.definitions);
    if ((result & 0x10000) == 0 || table.size <= static_cast<int64_t>(index) || index >= UINT16_MAX)
        return std::nullopt;
    // First-aid records store the native definition index plus one, with zero for no item.
    return static_cast<uint16_t>(index + 1);
}

size_t careOffset(bool splint) noexcept
{
    return splint ? 0x40 : 0x20;
}

std::string_view careItem(const unsigned char* image, const unsigned char* row, bool splint) noexcept
{
    const uint16_t id = read<uint16_t>(row + careOffset(splint));
    const auto table = read<DefinitionTable>(image + bodyLayout().definitions);
    if (!id || id > table.size || !table.data)
        return {};
    const auto* record = table.data + (id - 1) * nativeItemDefinitionStride();
    if (!readable(record, sizeof(OdinString)))
        return {};
    const auto name = read<OdinString>(record);
    if (name.size <= 0 || name.size > 512 || !readable(name.data, static_cast<size_t>(name.size)))
        return {};
    return {name.data, static_cast<size_t>(name.size)};
}

bool setCareItem(const unsigned char* image, const ItemEdits& items, unsigned char* row, bool splint,
    std::string_view fullType) noexcept
{
    const auto definition = careDefinition(image, items, fullType);
    if (!definition)
        return false;
    write(row + careOffset(splint), *definition);
    return true;
}

bool setBandage(const unsigned char* image, const ItemEdits& items, unsigned char* row,
    bool enabled, float life, bool alcoholic, std::string_view fullType) noexcept
{
    if (!std::isfinite(life) || !setCareItem(image, items, row, false, enabled ? fullType : std::string_view{}))
        return false;
    row[0x18] = enabled;
    write(row + 0x1c, life);
    if (enabled) {
        row[0x19] = alcoholic;
        row[0x28] = 1;
    } else {
        write(row + 0x60, 0.f);
        write(row + 0x64, 0.f);
        write(row + 0x68, 0.f);
    }
    if (life <= 0.f)
        row[0x19] = 0;
    return true;
}

bool setSplint(unsigned char* row, bool enabled, float factor) noexcept
{
    if (!std::isfinite(factor) || enabled != (factor > 0.f))
        return false;
    write(row + 0x3c, factor);
    if (enabled)
        row[0x49] = 1;
    return true;
}

const Handle& handle(lua_State* l, const char* type)
{
    return *static_cast<const Handle*>(luaL_checkudata(l, 1, type));
}

void pushHandle(lua_State* l, const char* type, int64_t generation, int index = bodyIndex, int uservalues = 0)
{
    auto& value = *static_cast<Handle*>(lua_newuserdatauv(l, sizeof(Handle), uservalues));
    value = {generation, index};
    luaL_setmetatable(l, type);
}

const PartEnum& closeEnum(lua_State* l)
{
    return *static_cast<const PartEnum*>(lua_touserdata(l, lua_upvalueindex(1)));
}

int enumValue(lua_State* l, int index, const PartEnum& type, int whenNil)
{
    if (lua_isnoneornil(l, index))
        return whenNil;
    return *static_cast<const int*>(luaL_checkudata(l, index, type.metatable));
}

int pushEnum(lua_State* l, const PartEnum& type, int value)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &type);
    lua_rawgeti(l, -1, value);
    lua_remove(l, -2);
    return 1;
}

int pushDisplayName(lua_State* l, int name)
{
    lua_getglobal(l, "getText");
    if (!lua_isfunction(l, -1)) {
        lua_pop(l, 1);
        lua_pushstring(l, names[name].textKey);
        return 1;
    }
    lua_pushstring(l, names[name].textKey);
    lua_call(l, 1, 1);
    return 1;
}

int enumFromIndex(lua_State* l)
{
    const auto& type = closeEnum(l);
    const auto index = luaL_checkinteger(l, 1);
    return pushEnum(l, type, 0 <= index && index < type.max ? static_cast<int>(index) : type.max);
}

int enumFromString(lua_State* l)
{
    const auto& type = closeEnum(l);
    const char* name = lua_isnoneornil(l, 1) ? "" : luaL_checkstring(l, 1);
    int index = 0;
    for (; index < type.max; ++index) {
        const auto* known = names[index].name;
        if (type.blood ? std::strcmp(known, name) == 0 : _stricmp(known, name) == 0)
            break;
    }
    return pushEnum(l, type, index);
}

int enumIndex(lua_State* l)
{
    lua_pushinteger(l, enumValue(l, 1, closeEnum(l), 0));
    return 1;
}

int enumName(lua_State* l)
{
    const auto& type = closeEnum(l);
    lua_pushstring(l, names[type.nameIndex(enumValue(l, 1, type, type.max))].name);
    return 1;
}

int enumDisplayName(lua_State* l)
{
    const auto& type = closeEnum(l);
    return pushDisplayName(l, type.nameIndex(enumValue(l, 1, type, type.max)));
}

int bodyEnumString(lua_State* l)
{
    const int value = enumValue(l, 1, medical, medical.max);
    lua_pushstring(l, value == medical.max ? "Unknown Body Part" : names[value].name);
    return 1;
}

int enumCoefficient(lua_State* l)
{
    const auto coefficient = lua_tointeger(l, lua_upvalueindex(1));
    const auto index = coefficient < 3 ? luaL_checkinteger(l, 1) : enumValue(l, 1, medical, medical.max);
    lua_pushnumber(l, modifiers[0 <= index && index < medical.max ? index : medical.max][coefficient]);
    return 1;
}

void enumMethod(lua_State* l, const PartEnum& type, const char* name, lua_CFunction fn)
{
    lua_pushlightuserdata(l, const_cast<PartEnum*>(&type));
    lua_pushcclosure(l, fn, 1);
    lua_setfield(l, -2, name);
}

void exposeEnum(lua_State* l, const PartEnum& type)
{
    luaL_newmetatable(l, type.metatable);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushstring(l, type.global);
    lua_setfield(l, -2, "__metatable");
    enumMethod(l, type, "index", enumIndex);
    enumMethod(l, type, "ordinal", enumIndex);
    enumMethod(l, type, "name", enumName);
    enumMethod(l, type, "__tostring", enumName);
    if (type.blood)
        enumMethod(l, type, "getDisplayName", enumDisplayName);
    lua_pop(l, 1);

    lua_newtable(l);
    lua_createtable(l, type.max + 1, 0);
    for (int index = 0; index <= type.max; ++index) {
        *static_cast<int*>(lua_newuserdatauv(l, sizeof(int), 0)) = index;
        luaL_setmetatable(l, type.metatable);
        lua_pushvalue(l, -1);
        lua_setfield(l, -4, names[type.nameIndex(index)].name);
        lua_rawseti(l, -2, index);
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &type);
    enumMethod(l, type, "FromIndex", enumFromIndex);
    enumMethod(l, type, "FromString", enumFromString);
    enumMethod(l, type, "ToIndex", enumIndex);
    if (!type.blood) {
        enumMethod(l, type, "getDisplayName", enumDisplayName);
        lua_pushcfunction(l, bodyEnumString);
        lua_setfield(l, -2, "ToString");
        constexpr const char* coefficients[] = {"getPainModifyer", "getDamageModifyer", "getBleedingTimeModifyer",
            "GetSkinSurface", "GetDistToCore", "GetUmbrellaMod", "GetMaxActionPenalty", "GetMaxMovementPenalty"};
        for (size_t index = 0; index < std::size(coefficients); ++index) {
            lua_pushinteger(l, static_cast<lua_Integer>(index));
            lua_pushcclosure(l, enumCoefficient, 1);
            lua_setfield(l, -2, coefficients[index]);
        }
    }
    lua_setglobal(l, type.global);
}

struct MethodField { const char* name; BodyField field; };

struct ThermalMethod {
    const char* name;
    int field;
    bool forUi = false;
};

void bindThermalFields(lua_State* l, lua_CFunction fn, const ThermalMethod* methods, size_t count)
{
    for (size_t index = 0; index < count; ++index) {
        lua_pushinteger(l, methods[index].field);
        lua_pushboolean(l, methods[index].forUi);
        lua_pushcclosure(l, fn, 2);
        lua_setfield(l, -2, methods[index].name);
    }
}

void bindFields(lua_State* l, lua_CFunction fn, const MethodField* methods, size_t count)
{
    for (size_t index = 0; index < count; ++index) {
        lua_pushinteger(l, methods[index].field);
        lua_pushcclosure(l, fn, 1);
        lua_setfield(l, -2, methods[index].name);
    }
}

void makeMetatable(lua_State* l, const char* name, const luaL_Reg* methods)
{
    luaL_newmetatable(l, name);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
    luaL_setfuncs(l, methods, 0);
}

int pushValue(lua_State* l, const unsigned char* body, int index, BodyField field)
{
    const float value = bodyValue(body - bodyLayout().playerBody, body, index, field);
    if (!std::isfinite(value))
        return luaL_error(l, "Invalid native body state");
    const auto kind = fields[field].kind;
    if (kind == Kind::Flag || kind == Kind::Positive || kind == Kind::NonPositive || kind == Kind::Injured)
        lua_pushboolean(l, value != 0.f);
    else
        lua_pushnumber(l, value);
    return 1;
}

int checkedPartIndex(lua_State* l, bool byType)
{
    const auto index = byType ? enumValue(l, 2, medical, 0) : luaL_checkinteger(l, 2);
    luaL_argcheck(l, 0 <= index && index < partCount, 2, "body part index out of range");
    return static_cast<int>(index);
}

bool checkBool(lua_State* l, int index)
{
    luaL_checktype(l, index, LUA_TBOOLEAN);
    return lua_toboolean(l, index) != 0;
}

std::string_view optionalCareName(lua_State* l, int index)
{
    size_t size = 0;
    const char* name = luaL_optlstring(l, index, "", &size);
    return {name, size};
}

const unsigned char* javaReadBody(jlong revision, jlong actor) noexcept
{
    if (!javaImage || javaRevision != static_cast<uint64_t>(revision))
        return nullptr;
    if (actor == 0)
        return javaBody.data();
    const auto* player = nativeSurvivorBody(static_cast<uint64_t>(revision), actor);
    return player && readable(player + nativeBodyDamageOffset, nativeBodyDamageSize) ?
        player + nativeBodyDamageOffset : nullptr;
}

unsigned char* javaWriteBody(jlong revision, jlong actor) noexcept
{
    if (!javaImage || javaRevision != static_cast<uint64_t>(revision) || javaThread != GetCurrentThreadId() ||
        networkRole() != NetworkRole::Standalone)
        return nullptr;
    const auto* survivor = actor == 0 ? nullptr : nativeSurvivorBody(static_cast<uint64_t>(revision), actor, true);
    const auto* body = actor == 0 ? playerBody(javaImage) : survivor ? survivor + nativeBodyDamageOffset : nullptr;
    return body && readable(body, nativeBodyDamageSize, true) ? const_cast<unsigned char*>(body) : nullptr;
}

void* bodyContext(jlong world, bool writable = true) noexcept
{
    const auto revision = static_cast<uint64_t>(world);
    return ef4Layout() ? nativeSurvivorContext(revision, writable) : nativePlayerVitalsContext(revision, writable);
}

bool adjustHealth(const unsigned char* image, unsigned char* live, void* context, float points) noexcept
{
    const auto& layout = bodyLayout();
    if (!live || !context || !std::isfinite(points))
        return false;
    if (points != 0.f) {
        const float maximum = readFloat(live + partMaxOffset);
        if (live[ef4PlayerDeadOffset - nativeBodyDamageOffset] != 0 || !std::isfinite(maximum) || maximum <= 0.f)
            return false;
        if (points < 0.f) {
            using Reduce = void (*)(unsigned char*, float, void*);
            reinterpret_cast<Reduce>(image + layout.reduceHealth)(live, -points, context);
        } else {
            int injured = 0;
            for (int index = 0; index < partCount; ++index)
                injured += readFloat(live + partOffset(index)) < maximum ? 1 : 0;
            if (injured != 0) {
                const float share = (points / static_cast<float>(injured)) * (maximum / 100.f);
                for (int index = 0; index < partCount; ++index) {
                    auto* part = live + partOffset(index);
                    write(part, std::min(maximum, readFloat(part) + share));
                }
            }
        }
    }
    using Recompute = void (*)(unsigned char*, void*);
    reinterpret_cast<Recompute>(image + layout.recomputeHealth)(live, context);
    return true;
}

jboolean JNICALL javaAdjustHealth(JNIEnv*, jclass, jlong revision, jlong actor, jfloat points) noexcept
{
    const std::lock_guard lock(javaMutex);
    auto* live = javaWriteBody(revision, actor);
    if (!adjustHealth(javaImage, live, bodyContext(revision), points))
        return JNI_FALSE;
    if (actor == 0)
        std::memcpy(javaBody.data(), live, javaBody.size());
    return JNI_TRUE;
}

jboolean JNICALL javaUpdateClothing(JNIEnv*, jclass, jlong revision, jlong actor, jfloat wet, jfloat dry) noexcept
{
    if (!std::isfinite(wet) || !std::isfinite(dry) || wet < 0.f || wet > 100.f || dry < 0.f || dry > 100.f)
        return JNI_FALSE;
    const std::lock_guard lock(javaMutex);
    auto* live = javaWriteBody(revision, actor);
    void* context = bodyContext(revision);
    if (!live || !context || live[ef4PlayerDeadOffset - nativeBodyDamageOffset] != 0)
        return JNI_FALSE;
    auto* player = live - nativeBodyDamageOffset;
    auto* thermal = live + nativeThermoOffset;
    const auto& layout = bodyLayout();
    if (wet > 0.f || dry > 0.f) {
        using Wetness = void (*)(unsigned char*, unsigned char*, float, float, void*);
        reinterpret_cast<Wetness>(javaImage + layout.clothingWetness)(player, thermal, wet, dry, context);
        float total = 0.f;
        for (int index = 0; index < partCount; ++index)
            total += readFloat(thermal + bodyWetnessOffset + static_cast<size_t>(index) * sizeof(float));
        write(thermal + 0x300, total / static_cast<float>(partCount));
    }
    using Coverage = void (*)(unsigned char*, unsigned char*, void*);
    reinterpret_cast<Coverage>(javaImage + layout.clothingCoverage)(player, thermal, context);
    if (actor == 0)
        std::memcpy(javaBody.data() + nativeThermoOffset, thermal, thermalSnapshotSize);
    return JNI_TRUE;
}

jboolean JNICALL javaUpdateIllness(JNIEnv*, jclass, jlong revision, jlong actor) noexcept
{
    // The local player's native simulation already advances this routine and its cold tail call.
    if (actor == 0)
        return JNI_FALSE;
    const std::lock_guard lock(javaMutex);
    auto* live = javaWriteBody(revision, actor);
    auto* context = bodyContext(revision);
    if (!live || !context || live[ef4PlayerDeadOffset - nativeBodyDamageOffset] != 0)
        return JNI_FALSE;
    using Update = void (*)(unsigned char*, float, void*);
    constexpr float nativeIllnessStep = 0.8f;
    reinterpret_cast<Update>(javaImage + bodyLayout().stepIllness)(live - nativeBodyDamageOffset, nativeIllnessStep, context);
    return JNI_TRUE;
}

jfloat JNICALL javaColdRisk(JNIEnv*, jclass, jlong revision, jlong actor) noexcept
{
    const std::lock_guard lock(javaMutex);
    const auto* published = javaReadBody(revision, actor);
    const auto* live = actor == 0 ? playerBody(javaImage) : published;
    auto* context = bodyContext(revision, false);
    if (!published || !live || !context)
        return unavailable;
    using Risk = float (*)(const unsigned char*, const unsigned char*, void*);
    return reinterpret_cast<Risk>(javaImage + bodyLayout().coldRisk)(live - nativeBodyDamageOffset,
        live + nativeThermoOffset, context);
}

float metabolicRateFraction(float current, float target) noexcept
{
    return target > current ? 0.001f : 0.0004f;
}

float thermalMovementScale(const unsigned char* player, void* context) noexcept
{
    // Native moodle indexes 16 and 17 describe heat and cold on the same body.
    const int hot = readNativeMoodleLevel(javaImage, player, context, 16);
    const int cold = readNativeMoodleLevel(javaImage, player, context, 17);
    const auto level = hot >= 2 ? hot : cold;
    switch (level) {
    case 2: return 0.66f;
    case 3: return 0.33f;
    case 4: return 0.f;
    default: return 1.f;
    }
}

jboolean JNICALL javaUpdateThermal(JNIEnv*, jclass, jlong revision, jlong actor, jfloat target,
    jdouble mass, jfloat movementScale) noexcept
{
    const bool customTarget = std::isfinite(target);
    const bool customMass = std::isfinite(mass);
    const bool customMovement = std::isfinite(movementScale);
    if (actor == 0 || (customTarget && (target < 0.f || target > 10.3f)) ||
        (customMass && mass < 35.0) || (customMovement && (movementScale < 0.f || movementScale > 1.f)))
        return JNI_FALSE;
    const std::lock_guard lock(javaMutex);
    auto* live = javaWriteBody(revision, actor);
    auto* context = bodyContext(revision);
    if (!live || !context || live[ef4PlayerDeadOffset - nativeBodyDamageOffset] != 0)
        return JNI_FALSE;
    auto* player = live - nativeBodyDamageOffset;
    auto* thermal = live + nativeThermoOffset;
    const auto& layout = bodyLayout();
    const auto originalMass = readNativeNutrition(player, NutritionField::Weight);
    if (customMass && (!std::isfinite(originalMass) || originalMass < 35.0))
        return JNI_FALSE;

    float desiredRate = 0.f;
    bool overrideRate = false;
    if (customTarget && readFloat(thermal) > 0.f) {
        alignas(16) std::array<unsigned char, thermalSnapshotSize> probe{};
        std::memcpy(probe.data(), thermal, probe.size());
        using Metabolic = void (*)(const unsigned char*, unsigned char*, void*);
        reinterpret_cast<Metabolic>(javaImage + layout.stepMetabolicRate)(player, probe.data(), context);
        const float nativeTarget = readFloat(probe.data() + 8);
        const float nativeRate = readFloat(probe.data() + 4);
        const float nativeReal = readFloat(probe.data() + 12);
        if (std::isfinite(nativeTarget) && std::isfinite(nativeRate) && std::isfinite(nativeReal) && nativeRate > 0.f) {
            const float currentRate = readFloat(thermal + 4);
            desiredRate = currentRate + (target - currentRate) * metabolicRateFraction(currentRate, target);
            const float nativeEnergy = std::max(0.2f, nativeReal / nativeRate);
            const float nativeScale = thermalMovementScale(player, context);
            const float targetEnergy = customMovement && nativeScale > 0.f ?
                0.2f + (nativeEnergy - 0.2f) * movementScale / nativeScale : nativeEnergy;
            const float nativeDesiredRate = desiredRate * targetEnergy / nativeEnergy;
            const float response = metabolicRateFraction(nativeDesiredRate, nativeTarget);
            // Retain the native full step and solve for the prior rate that produces the requested heat input.
            write(thermal + 4, (nativeDesiredRate - nativeTarget * response) / (1.f - response));
            overrideRate = true;
        }
    }

    if (customMass)
        writeNativeNutrition(player, NutritionField::Weight, mass);
    using Update = void (*)(unsigned char*, void*);
    reinterpret_cast<Update>(javaImage + layout.stepThermal)(player, context);
    if (customMass)
        writeNativeNutrition(player, NutritionField::Weight, originalMass);
    if (overrideRate) {
        write(thermal + 4, desiredRate);
        write(thermal + 8, static_cast<float>(target));
    }
    return JNI_TRUE;
}

bool validThermalSnapshot(const unsigned char* thermal) noexcept
{
    for (size_t offset = 0; offset < thermalSnapshotSize; offset += sizeof(float)) {
        if (offset == 0x294 || offset == 0x308) {
            if (thermal[offset] > 1)
                return false;
        } else if (!std::isfinite(readFloat(thermal + offset))) {
            return false;
        }
    }
    const auto core = readFloat(thermal + nativeCoreTemperatureOffset - nativeThermoOffset);
    return core >= 0.f && core <= 100.f;
}

bool validBodySnapshot(const unsigned char* image, const unsigned char* body, const unsigned char* live) noexcept
{
    constexpr size_t flags[] = {0x05, 0x18, 0x19, 0x28, 0x29, 0x30, 0x42, 0x48, 0x49, 0x54};
    constexpr size_t numbers[] = {0x08, 0x0c, 0x10, 0x14, 0x1c, 0x24, 0x2c, 0x34, 0x38, 0x3c,
        0x44, 0x4c, 0x50, 0x58, 0x5c, 0x60, 0x64, 0x68};
    const auto maximum = readFloat(live + partMaxOffset);
    const auto overall = readFloat(body + 0x738);
    if (!std::isfinite(maximum) || maximum <= 0.f || readFloat(body + partMaxOffset) != maximum ||
        !std::isfinite(overall) || overall < 0.f || overall > 100.f || body[0] > 1 || body[0x73c] > 1)
        return false;
    for (int index = 0; index < partCount; ++index) {
        const auto* row = body + partOffset(index);
        const auto health = readFloat(row);
        if (!std::isfinite(health) || health < 0.f || health > std::max(maximum, 100.f) || row[4] > 7 ||
            std::any_of(std::begin(flags), std::end(flags), [row](size_t off) { return row[off] > 1; }) ||
            std::any_of(std::begin(numbers), std::end(numbers), [row](size_t off) { return !std::isfinite(readFloat(row + off)); }))
            return false;
        for (const bool splint : {false, true}) {
            if (read<uint16_t>(row + careOffset(splint)) && careItem(image, row, splint).empty())
                return false;
        }
    }
    constexpr size_t timers[] = {0x734, 0x748, 0x74c, 0x750, 0x754, 0x760, 0x764, 0x768, 0x76c,
        0x770, 0x774, 0x778, 0x77c, 0x780, sicknessOffset, sicknessOffset + 0xc,
        sicknessOffset + 0x10, sicknessOffset + 0x14};
    return std::isfinite(read<double>(body + 0x740)) && std::isfinite(read<double>(body + 0x788)) &&
        std::none_of(std::begin(timers), std::end(timers), [body](size_t off) { return !std::isfinite(readFloat(body + off)); });
}

jbyteArray JNICALL javaCaptureBody(JNIEnv* env, jclass, jlong revision, jlong actor, jboolean thermalOnly) noexcept
{
    const size_t start = thermalOnly ? nativeThermoOffset : 0;
    const auto length = static_cast<jsize>(thermalOnly ? thermalSnapshotSize : nativeBodyDamageSize);
    const std::lock_guard lock(javaMutex);
    const auto* body = javaReadBody(revision, actor);
    if (!body)
        return nullptr;
    const auto result = env->NewByteArray(length);
    if (result)
        env->SetByteArrayRegion(result, 0, length, reinterpret_cast<const jbyte*>(body + start));
    return result;
}

jboolean JNICALL javaRestoreBody(JNIEnv* env, jclass, jlong revision, jlong actor, jbyteArray snapshot,
    jboolean thermalOnly) noexcept
{
    const size_t start = thermalOnly ? nativeThermoOffset : 0;
    const auto length = static_cast<jsize>(thermalOnly ? thermalSnapshotSize : nativeBodyDamageSize);
    if (!snapshot || env->GetArrayLength(snapshot) != length)
        return JNI_FALSE;
    std::array<unsigned char, nativeBodyDamageSize> bytes{};
    env->GetByteArrayRegion(snapshot, 0, length, reinterpret_cast<jbyte*>(bytes.data() + start));
    if (env->ExceptionCheck() || !validThermalSnapshot(bytes.data() + nativeThermoOffset))
        return JNI_FALSE;
    const std::lock_guard lock(javaMutex);
    auto* body = javaWriteBody(revision, actor);
    if (!body ||
        (!thermalOnly && !validBodySnapshot(javaImage, bytes.data(), body)))
        return JNI_FALSE;
    std::memcpy(body + start, bytes.data() + start, static_cast<size_t>(length));
    if (actor == 0)
        std::memcpy(javaBody.data() + start, bytes.data() + start, static_cast<size_t>(length));
    return JNI_TRUE;
}

jfloat JNICALL javaRead(JNIEnv*, jclass, jlong revision, jlong actor, jint index, jint property) noexcept
{
    if (property < 0 || property >= FieldCount ||
        (property >= OverallHealth ? index != bodyIndex : index < 0 || index >= partCount))
        return unavailable;
    const std::lock_guard lock(javaMutex);
    const auto* body = javaReadBody(revision, actor);
    return body ? bodyValue(javaImage, body, index, static_cast<BodyField>(property)) : unavailable;
}

jfloat JNICALL javaReadThermal(JNIEnv*, jclass, jlong revision, jlong actor, jint node, jint field, jboolean ui) noexcept
{
    const std::lock_guard lock(javaMutex);
    const auto* body = javaReadBody(revision, actor);
    return body ? thermalValue(body, node, field, ui != JNI_FALSE) : unavailable;
}

jfloat JNICALL javaCoefficient(JNIEnv*, jclass, jint index, jint coefficient) noexcept
{
    if (coefficient < 0 || coefficient >= 8)
        return unavailable;
    return modifiers[0 <= index && index < partCount ? index : partCount][coefficient];
}

jstring JNICALL javaDisplayName(JNIEnv* env, jclass, jint index, jboolean isBlood) noexcept
{
    const auto& type = isBlood ? blood : medical;
    const auto name = type.nameIndex(0 <= index && index < type.max ? index : type.max);
    try {
        const std::lock_guard lock(javaMutex);
        const std::string_view selected = displayNames[name];
        return pzre::javaString(env, selected.empty() ? names[name].textKey : selected);
    } catch (...) {
        return env->NewStringUTF(names[name].textKey);
    }
}

template<class Edit>
bool editJava(jlong revision, jlong actor, jint index, Edit edit)
{
    if (index < 0 || index >= partCount)
        return false;
    const std::lock_guard lock(javaMutex);
    if (!javaImage || !javaItems || javaRevision != static_cast<uint64_t>(revision) ||
        javaThread != GetCurrentThreadId())
        return false;
    const auto* survivor = actor != 0 ? nativeSurvivorBody(static_cast<uint64_t>(revision), actor, true) : nullptr;
    const auto* body = actor == 0 ? playerBody(javaImage) : survivor ? survivor + nativeBodyDamageOffset : nullptr;
    auto* row = body ? writablePart(body, index) : nullptr;
    if (!row || !edit(row))
        return false;
    if (actor == 0)
        std::memcpy(javaBody.data() + partOffset(index), row, partStride);
    return true;
}

jboolean JNICALL javaWrite(JNIEnv*, jclass, jlong revision, jlong actor, jint index, jint property, jfloat value, jboolean add) noexcept
{
    return property >= 0 && property < OverallHealth && editJava(revision, actor, index, [=](unsigned char* row) {
        return editField(row, static_cast<BodyField>(property), value, add != JNI_FALSE);
    });
}

jboolean JNICALL javaBandage(JNIEnv* env, jclass, jlong revision, jlong actor, jint index, jboolean enabled, jfloat life,
    jboolean alcoholic, jstring fullType) noexcept
{
    try {
        const auto name = fullType ? luaString(env, fullType) : std::string{};
        return !env->ExceptionCheck() && editJava(revision, actor, index, [&](unsigned char* row) {
            return setBandage(javaImage, *javaItems, row, enabled != JNI_FALSE, life, alcoholic != JNI_FALSE, name);
        });
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean JNICALL javaSplint(JNIEnv*, jclass, jlong revision, jlong actor, jint index, jboolean enabled, jfloat factor) noexcept
{
    return editJava(revision, actor, index, [=](unsigned char* row) { return setSplint(row, enabled != JNI_FALSE, factor); });
}

jstring JNICALL javaCareItem(JNIEnv* env, jclass, jlong revision, jlong actor, jint index, jboolean isSplint) noexcept
{
    if (index < 0 || index >= partCount)
        return nullptr;
    try {
        const std::lock_guard lock(javaMutex);
        const auto* body = javaReadBody(revision, actor);
        if (!body || !javaItems)
            return nullptr;
        const auto name = careItem(javaImage, body + partOffset(index), isSplint != JNI_FALSE);
        if (name.empty())
            return nullptr;
        std::string fullType(javaItems->moduleName(name));
        fullType.push_back('.');
        fullType += javaItems->typeName(name);
        return javaString(env, fullType);
    } catch (...) {
        return nullptr;
    }
}

jboolean JNICALL javaSetCareItem(JNIEnv* env, jclass, jlong revision, jlong actor, jint index, jboolean isSplint,
    jstring fullType) noexcept
{
    try {
        const auto name = fullType ? luaString(env, fullType) : std::string{};
        return !env->ExceptionCheck() && editJava(revision, actor, index, [&](unsigned char* row) {
            return setCareItem(javaImage, *javaItems, row, isSplint != JNI_FALSE, name);
        });
    } catch (...) {
        return JNI_FALSE;
    }
}

void cacheDisplayNames(lua_State* l)
{
    std::array<std::string, std::size(names)> selected;
    for (size_t index = 0; index < selected.size(); ++index) {
        pushDisplayName(l, static_cast<int>(index));
        size_t length = 0;
        if (const char* name = lua_tolstring(l, -1, &length))
            selected[index].assign(name, length);
        lua_pop(l, 1);
    }
    const std::lock_guard lock(javaMutex);
    displayNames.swap(selected);
}
}

void LuaBodyDamage::expose(lua_State* l, const ItemEdits& itemDefinitions)
{
    items = &itemDefinitions;
    exposeEnum(l, medical);
    exposeEnum(l, blood);
    cacheDisplayNames(l);
    lua_pushlightuserdata(l, this);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &bindingKey);

    constexpr luaL_Reg damageMethods[] = {{"getBodyParts", parts}, {"getBodyPart", part},
        {"getBodyPartHealth", bodyPartHealth}, {"IsInfected", infected}, {"isInfected", infected}, {"isInf", infected},
        {"SetBandaged", setBodyBandage}, {"getThermoregulator", thermoregulator},
        {nullptr, nullptr}};
    constexpr MethodField damageFields[] = {{"getHealth", OverallHealth}, {"getOverallBodyHealth", OverallHealth},
        {"getInfectionLevel", InfectionLevel}, {"getApparentInfectionLevel", InfectionLevel}, {"getFoodSicknessLevel", FoodSickness}};
    makeMetatable(l, damageClass, damageMethods);
    if (eightELayout()) {
        lua_pushcfunction(l, [](lua_State* l) {
            const auto* body = checkedBody(l, handle(l, damageClass).generation);
            const float amount = static_cast<float>(luaL_checknumber(l, 2));
            luaL_argcheck(l, std::isfinite(amount) && amount >= 0.f, 2, "invalid health reduction");
            const auto* image = body - bodyLayout().playerBody;
            const auto revision = worldSaveState().revision;
            auto* context = nativePlayerVitalsContext(revision, true);
            if (!writablePart(body, 0) || !readable(body, nativeBodyDamageSize, true) ||
                !adjustHealth(image, const_cast<unsigned char*>(body), context, -std::min(amount, 100.f)))
                return luaL_error(l, "health changes require an active standalone player");
            const std::lock_guard lock(javaMutex);
            if (javaImage == image && javaRevision == revision)
                std::memcpy(javaBody.data(), body, javaBody.size());
            return 0;
        });
        lua_setfield(l, -2, "ReduceGeneralHealth");
    }
    bindFields(l, bodyField, damageFields, std::size(damageFields));
    lua_pop(l, 1);

    constexpr luaL_Reg listMethods[] = {{"size", listSize}, {"get", listGet}, {nullptr, nullptr}};
    makeMetatable(l, listClass, listMethods);
    lua_pop(l, 1);

    constexpr luaL_Reg regulatorMethods[] = {
        {"getNodeSize", [](lua_State* l) {
            checkedBody(l, handle(l, regulatorClass).generation);
            lua_pushinteger(l, partCount);
            return 1;
        }},
        {nullptr, nullptr}
    };
    makeMetatable(l, regulatorClass, regulatorMethods);
    constexpr struct { const char* name; int selector; } nodeLookups[]{
        {"getNode", 0}, {"getNodeForType", 1}, {"getNodeForBloodType", 2}
    };
    for (const auto& lookup : nodeLookups) {
        lua_pushinteger(l, lookup.selector);
        lua_pushcclosure(l, thermalNode, 1);
        lua_setfield(l, -2, lookup.name);
    }
    constexpr ThermalMethod thermalMetrics[] = {
        {"getCoreTemperature", CoreTemperature}, {"getCoreCelcius", CoreTemperature},
        {"getCoreTemperatureUI", CoreTemperature, true}, {"getSetPoint", SetPoint},
        {"getMetabolicRate", MetabolicRate}, {"getMetabolicTarget", MetabolicTarget},
        {"getMetabolicRateReal", MetabolicRateReal}, {"getHeatGeneration", MetabolicRateReal},
        {"getHeatGenerationUI", MetabolicRateReal, true},
        {"getExternalAirTemperature", AirTemperature}, {"getTemperatureAir", AirTemperature},
        {"getTemperatureAirAndWind", WindTemperature}, {"getCoreHeatDelta", CoreHeatDelta},
        {"getCoreRateOfChange", CoreRate}, {"getBodyHeatDelta", BodyHeatDelta}, {"getThermalDamage", ThermalDamage},
    };
    bindThermalFields(l, thermalField, thermalMetrics, std::size(thermalMetrics));
    lua_pop(l, 1);

    constexpr luaL_Reg nodeMethods[] = {{nullptr, nullptr}};
    makeMetatable(l, thermalNodeClass, nodeMethods);
    constexpr ThermalMethod nodeMetrics[] = {
        {"getCelcius", NodeTemperature},
        {"getSkinCelcius", SkinTemperature}, {"getSkinCelciusUI", SkinTemperature, true},
        {"getHeatDelta", HeatDelta}, {"getHeatDeltaUI", HeatDelta, true},
        {"getPrimaryDelta", PrimaryDelta}, {"getPrimaryDeltaUI", PrimaryDelta, true},
        {"getSecondaryDelta", SecondaryDelta}, {"getSecondaryDeltaUI", SecondaryDelta, true},
        {"getInsulation", Insulation}, {"getInsulationUI", Insulation, true},
        {"getWindresist", WindResistance}, {"getWindresistUI", WindResistance, true},
        {"getClothingWetness", ClothingWetness}, {"getClothingWetnessUI", ClothingWetness, true},
        {"getBodyWetness", BodyWetness}, {"getBodyWetnessUI", BodyWetness, true},
        {"getBodyResponse", BodyResponse}, {"getBodyResponseUI", BodyResponse, true},
    };
    bindThermalFields(l, thermalField, nodeMetrics, std::size(nodeMetrics));
    lua_pop(l, 1);

    constexpr luaL_Reg partMethods[] = {{"getType", partType}, {"setBandaged", setPartBandage},
        {"setSplint", setPartSplint}, {"getIndex", [](lua_State* l) {
            lua_pushinteger(l, handle(l, partClass).index);
            return 1;
        }}, {"haveBullet", [](lua_State* l) {
            checkedBody(l, handle(l, partClass).generation);
            // Body_Part_State represents gunshot injuries as deep wounds. It has no lodged-bullet flag.
            lua_pushboolean(l, false);
            return 1;
        }}, {nullptr, nullptr}};
    constexpr MethodField partFields[] = {
        {"getHealth", PartHealth}, {"getScratchTime", ScratchTime}, {"getCutTime", CutTime},
        {"getBiteTime", BiteTime}, {"getBleedingTime", BleedingTime}, {"getBandageLife", BandageLife},
        {"getAlcoholLevel", AlcoholLevel}, {"getDeepWoundTime", DeepWoundTime}, {"getStitchTime", StitchTime},
        {"getFractureTime", FractureTime}, {"getSplintFactor", SplintFactor}, {"getAdditionalPain", AdditionalPain},
        {"getWoundInfectionLevel", WoundInfectionLevel}, {"getBurnTime", BurnTime}, {"getLastTimeBurnWash", LastBurnWash},
        {"getStiffness", Stiffness}, {"getPlantainFactor", Plantain}, {"getComfreyFactor", Comfrey},
        {"getGarlicFactor", Garlic}, {"getPain", PartPain}, {"scratched", Scratched}, {"isScratched", Scratched},
        {"isCut", Cut}, {"cut", Cut}, {"bitten", Bitten}, {"isBitten", Bitten}, {"bleeding", Bleeding},
        {"bandaged", Bandaged}, {"isInfectedWound", InfectedWound}, {"IsInfected", PartInfected}, {"haveGlass", Glass},
        {"deepWounded", DeepWounded}, {"isDeepWounded", DeepWounded}, {"stitched", Stitched}, {"isSplint", Splint},
        {"isBurnt", Burnt}, {"isNeedBurnWash", NeedBurnWash}, {"HasInjury", HasInjury}, {"isBandageDirty", DirtyBandage},
    };
    constexpr MethodField edits[] = {
        {"setScratchTime", ScratchTime}, {"setCutTime", CutTime}, {"setBiteTime", BiteTime},
        {"setBleedingTime", BleedingTime}, {"setBandageLife", BandageLife}, {"setAlcoholLevel", AlcoholLevel},
        {"setDeepWoundTime", DeepWoundTime}, {"setStitchTime", StitchTime}, {"setFractureTime", FractureTime},
        {"setSplintFactor", SplintFactor}, {"setAdditionalPain", AdditionalPain}, {"setWoundInfectionLevel", WoundInfectionLevel},
        {"setBurnTime", BurnTime}, {"setLastTimeBurnWash", LastBurnWash}, {"setStiffness", Stiffness},
        {"setPlantainFactor", Plantain}, {"setComfreyFactor", Comfrey}, {"setGarlicFactor", Garlic},
        {"setInfectedWound", InfectedWound}, {"setHaveGlass", Glass}, {"setNeedBurnWash", NeedBurnWash},
    };
    makeMetatable(l, partClass, partMethods);
    if (eightELayout()) {
        // The fork stores cut/scratch flags and timers separately. Its deep
        // wound timer also represents gunshot wounds, with no retained object.
        for (const auto& [name, kind] : {std::pair{"setCut", Cut}, {"setScratched", Scratched},
                {"generateDeepWound", DeepWounded}, {"setHaveBullet", DeepWounded}}) {
            lua_pushinteger(l, kind);
            lua_pushcclosure(l, [](lua_State* l) {
                const auto& value = handle(l, partClass);
                const auto* body = checkedBody(l, value.generation);
                const auto kind = static_cast<BodyField>(lua_tointeger(l, lua_upvalueindex(1)));
                const bool enabled = kind == DeepWounded && lua_gettop(l) == 1 ? true : checkBool(l, 2);
                if (kind == DeepWounded && !enabled) return 0;
                auto* row = writablePart(body, value.index);
                if (!row || !nativePlayerVitalsContext(worldSaveState().revision, true))
                    return luaL_error(l, "injuries require an active standalone player");
                const auto timer = kind == Cut ? CutTime : kind == Scratched ? ScratchTime : DeepWoundTime;
                auto* duration = row + fields[timer].offset;
                if (kind != DeepWounded) {
                    auto& flags = row[fields[kind].offset];
                    if (enabled) flags |= fields[kind].mask;
                    else flags &= ~fields[kind].mask;
                }
                // Use a short initial wound when the caller supplies no timer.
                write(duration, enabled ? std::max(1.f, readFloat(duration)) : 0.f);
                copyPartToJava(body, value.index, row);
                return 0;
            }, 1);
            lua_setfield(l, -2, name);
        }
    }
    bindFields(l, partField, partFields, std::size(partFields));
    bindFields(l, editPart, edits, std::size(edits));
    lua_pushinteger(l, Stiffness);
    lua_pushboolean(l, true);
    lua_pushcclosure(l, editPart, 2);
    lua_setfield(l, -2, "addStiffness");
    for (const bool isSplint : {false, true}) {
        lua_pushboolean(l, isSplint);
        lua_pushcclosure(l, getPartCareItem, 1);
        lua_setfield(l, -2, isSplint ? "getSplintItem" : "getBandageType");
        lua_pushboolean(l, isSplint);
        lua_pushcclosure(l, setPartCareItem, 1);
        lua_setfield(l, -2, isSplint ? "setSplintItem" : "setBandageType");
    }
    lua_pop(l, 1);
}

void LuaBodyDamage::beginFrame(const unsigned char* image, int64_t currentGeneration) noexcept
{
    body = playerBody(image);
    generation = currentGeneration;
}

const LuaBodyDamage& LuaBodyDamage::checked(lua_State* l, int64_t generation)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &bindingKey);
    const auto* binding = static_cast<const LuaBodyDamage*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    if (!binding || !binding->body || generation != binding->generation)
        luaL_error(l, "Body damage handle belongs to a different native player or world frame");
    return *binding;
}

const unsigned char* LuaBodyDamage::checkedBody(lua_State* l, int64_t generation)
{
    return checked(l, generation).body;
}

int LuaBodyDamage::pushPlayerBodyDamage(lua_State* l) const
{
    if (!body) {
        lua_pushnil(l);
        return 1;
    }
    lua_rawgetp(l, LUA_REGISTRYINDEX, &damageCacheKey);
    const auto* cached = static_cast<const Handle*>(lua_touserdata(l, -1));
    if (cached && cached->generation == generation)
        return 1;
    lua_pop(l, 1);
    pushHandle(l, damageClass, generation, bodyIndex, 2);
    pushHandle(l, listClass, generation, bodyIndex, 1);
    lua_createtable(l, partCount, 0);
    for (int index = 0; index < partCount; ++index) {
        pushHandle(l, partClass, generation, index);
        lua_rawseti(l, -2, index + 1);
    }
    lua_setiuservalue(l, -2, 1);
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &damageCacheKey);
    return 1;
}

void LuaBodyDamage::pushPlayerHealth(lua_State* l) const
{
    // Same native health and 0..1 scale as NativeActors.PlayerState.
    const float value = body ? readFloat(body + fields[OverallHealth].offset) : unavailable;
    if (std::isfinite(value))
        lua_pushnumber(l, std::clamp(value, 0.f, 100.f) / 100.f);
    else
        lua_pushnil(l);
}

float LuaBodyDamage::timedActionTimeModifier() const noexcept
{
    if (!body)
        return 1.f;
    constexpr float limbFactors[]{0.30f, 0.30f, 0.15f, 0.15f, 0.10f, 0.10f};
    constexpr size_t skinSurface = 3;
    float timeModifier = 1.f;
    for (int part = 0; part < static_cast<int>(std::size(limbFactors)); ++part) {
        const float temperature = thermalValue(body, part, SkinTemperature, false);
        if (std::isfinite(temperature) && temperature < 33.f) {
            const float cold = 1.f - (temperature - 20.f) / 13.f;
            timeModifier += cold * cold * 0.25f * modifiers[part][skinSurface] * limbFactors[part];
        }
    }
    return timeModifier;
}

int LuaBodyDamage::thermoregulator(lua_State* l)
{
    const auto generation = handle(l, damageClass).generation;
    checkedBody(l, generation);
    if (lua_getiuservalue(l, 1, 2) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    pushHandle(l, regulatorClass, generation, bodyIndex, 1);
    lua_createtable(l, partCount, 0);
    for (int index = 0; index < partCount; ++index) {
        pushHandle(l, thermalNodeClass, generation, index);
        lua_rawseti(l, -2, index + 1);
    }
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, 2);
    return 1;
}

int LuaBodyDamage::thermalNode(lua_State* l)
{
    checkedBody(l, handle(l, regulatorClass).generation);
    const int selector = static_cast<int>(lua_tointeger(l, lua_upvalueindex(1)));
    const auto index = selector == 0 ? luaL_checkinteger(l, 2) :
        enumValue(l, 2, selector == 1 ? medical : blood, 0);
    if (index < 0 || index >= partCount)
        lua_pushnil(l);
    else {
        lua_getiuservalue(l, 1, 1);
        lua_rawgeti(l, -1, index + 1);
    }
    return 1;
}

int LuaBodyDamage::thermalField(lua_State* l)
{
    const auto* selected = static_cast<const Handle*>(luaL_testudata(l, 1, regulatorClass));
    if (!selected)
        selected = &handle(l, thermalNodeClass);
    const auto* body = checkedBody(l, selected->generation);
    const int field = static_cast<int>(lua_tointeger(l, lua_upvalueindex(1)));
    const float value = thermalValue(body, selected->index, field, lua_toboolean(l, lua_upvalueindex(2)) != 0);
    if (!std::isfinite(value))
        return luaL_error(l, "Native thermoregulation is unavailable");
    lua_pushnumber(l, value);
    return 1;
}

int LuaBodyDamage::parts(lua_State* l)
{
    checkedBody(l, handle(l, damageClass).generation);
    lua_getiuservalue(l, 1, 1);
    return 1;
}

int LuaBodyDamage::part(lua_State* l)
{
    checkedBody(l, handle(l, damageClass).generation);
    const int index = checkedPartIndex(l, true);
    lua_getiuservalue(l, 1, 1);
    lua_getiuservalue(l, -1, 1);
    lua_rawgeti(l, -1, index + 1);
    return 1;
}

int LuaBodyDamage::listGet(lua_State* l)
{
    checkedBody(l, handle(l, listClass).generation);
    const int index = checkedPartIndex(l, false);
    lua_getiuservalue(l, 1, 1);
    lua_rawgeti(l, -1, index + 1);
    return 1;
}

int LuaBodyDamage::listSize(lua_State* l)
{
    checkedBody(l, handle(l, listClass).generation);
    lua_pushinteger(l, partCount);
    return 1;
}

int LuaBodyDamage::partType(lua_State* l)
{
    return pushEnum(l, medical, handle(l, partClass).index);
}

int LuaBodyDamage::partField(lua_State* l)
{
    const auto& value = handle(l, partClass);
    auto field = static_cast<BodyField>(lua_tointeger(l, lua_upvalueindex(1)));
    if (field == AdditionalPain && lua_toboolean(l, 2))
        field = AdditionalPainWithStiffness;
    return pushValue(l, checkedBody(l, value.generation), value.index, field);
}

int LuaBodyDamage::bodyField(lua_State* l)
{
    return pushValue(l, checkedBody(l, handle(l, damageClass).generation), bodyIndex,
        static_cast<BodyField>(lua_tointeger(l, lua_upvalueindex(1))));
}

int LuaBodyDamage::bodyPartHealth(lua_State* l)
{
    const auto* body = checkedBody(l, handle(l, damageClass).generation);
    return pushValue(l, body, checkedPartIndex(l, lua_type(l, 2) != LUA_TNUMBER), PartHealth);
}

int LuaBodyDamage::infected(lua_State* l)
{
    const auto* body = checkedBody(l, handle(l, damageClass).generation);
    if (lua_gettop(l) == 1)
        return pushValue(l, body, bodyIndex, BodyInfected);
    return pushValue(l, body, checkedPartIndex(l, lua_type(l, 2) != LUA_TNUMBER), PartInfected);
}

int LuaBodyDamage::editPart(lua_State* l)
{
    const auto& value = handle(l, partClass);
    const auto* body = checkedBody(l, value.generation);
    const auto field = static_cast<BodyField>(lua_tointeger(l, lua_upvalueindex(1)));
    const bool flag = fields[field].kind == Kind::Flag;
    const float updated = flag ? static_cast<float>(checkBool(l, 2)) : static_cast<float>(luaL_checknumber(l, 2));
    auto* row = writablePart(body, value.index);
    if (!row || !editField(row, field, updated, lua_toboolean(l, lua_upvalueindex(2)) != 0))
        return luaL_error(l, "The fork cannot apply this body field change to the active player");
    copyPartToJava(body, value.index, row);
    return 0;
}

int LuaBodyDamage::setBodyBandage(lua_State* l)
{
    const auto& binding = checked(l, handle(l, damageClass).generation);
    return binding.applyBandage(l, checkedPartIndex(l, false), 3);
}

int LuaBodyDamage::setPartBandage(lua_State* l)
{
    const auto& value = handle(l, partClass);
    return checked(l, value.generation).applyBandage(l, value.index, 2);
}

int LuaBodyDamage::applyBandage(lua_State* l, int index, int argument) const
{
    const bool enabled = checkBool(l, argument);
    const auto life = static_cast<float>(luaL_checknumber(l, argument + 1));
    const bool alcoholic = !lua_isnoneornil(l, argument + 2) && checkBool(l, argument + 2);
    const auto fullType = optionalCareName(l, argument + 3);
    auto* row = writablePart(body, index);
    if (!row || !setBandage(body - bodyLayout().playerBody, *items, row, enabled, life, alcoholic, fullType))
        return luaL_error(l, "The fork cannot apply this bandage to the active player");
    copyPartToJava(body, index, row);
    return 0;
}

int LuaBodyDamage::setPartSplint(lua_State* l)
{
    const auto& value = handle(l, partClass);
    const auto* body = checkedBody(l, value.generation);
    const bool enabled = checkBool(l, 2);
    const auto factor = static_cast<float>(luaL_checknumber(l, 3));
    auto* row = writablePart(body, value.index);
    if (!row || !setSplint(row, enabled, factor))
        return luaL_error(l, "The fork requires a positive factor for an applied splint and a nonpositive factor for removal");
    copyPartToJava(body, value.index, row);
    return 0;
}

int LuaBodyDamage::getPartCareItem(lua_State* l)
{
    const auto& value = handle(l, partClass);
    const auto& binding = checked(l, value.generation);
    const auto* body = binding.body;
    const bool isSplint = lua_toboolean(l, lua_upvalueindex(1)) != 0;
    const auto name = careItem(body - bodyLayout().playerBody, body + partOffset(value.index), isSplint);
    if (name.empty()) {
        lua_pushnil(l);
        return 1;
    }
    const auto module = binding.items->moduleName(name);
    const auto type = binding.items->typeName(name);
    lua_pushlstring(l, module.data(), module.size());
    lua_pushliteral(l, ".");
    lua_pushlstring(l, type.data(), type.size());
    lua_concat(l, 3);
    return 1;
}

int LuaBodyDamage::setPartCareItem(lua_State* l)
{
    const auto& value = handle(l, partClass);
    const auto& binding = checked(l, value.generation);
    const auto* body = binding.body;
    const bool isSplint = lua_toboolean(l, lua_upvalueindex(1)) != 0;
    const auto fullType = optionalCareName(l, 2);
    auto* row = writablePart(body, value.index);
    if (!row || !setCareItem(body - bodyLayout().playerBody, *binding.items, row, isSplint, fullType))
        return luaL_error(l, "The fork cannot use this body part treatment item");
    copyPartToJava(body, value.index, row);
    return 0;
}

bool bindJavaBodyDamage(JNIEnv* env, const ItemEdits& itemDefinitions) noexcept
{
    const jclass type = env->FindClass("pzre/bridge/NativeBodyDamage");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("read"), const_cast<char*>("(JJII)F"), reinterpret_cast<void*>(javaRead)},
        {const_cast<char*>("readThermal"), const_cast<char*>("(JJIIZ)F"), reinterpret_cast<void*>(javaReadThermal)},
        {const_cast<char*>("coefficient"), const_cast<char*>("(II)F"), reinterpret_cast<void*>(javaCoefficient)},
        {const_cast<char*>("displayName"), const_cast<char*>("(IZ)Ljava/lang/String;"), reinterpret_cast<void*>(javaDisplayName)},
        {const_cast<char*>("writeNative"), const_cast<char*>("(JJIIFZ)Z"), reinterpret_cast<void*>(javaWrite)},
        {const_cast<char*>("bandageNative"), const_cast<char*>("(JJIZFZLjava/lang/String;)Z"), reinterpret_cast<void*>(javaBandage)},
        {const_cast<char*>("splintNative"), const_cast<char*>("(JJIZF)Z"), reinterpret_cast<void*>(javaSplint)},
        {const_cast<char*>("careItemNative"), const_cast<char*>("(JJIZ)Ljava/lang/String;"), reinterpret_cast<void*>(javaCareItem)},
        {const_cast<char*>("setCareItemNative"), const_cast<char*>("(JJIZLjava/lang/String;)Z"), reinterpret_cast<void*>(javaSetCareItem)},
        {const_cast<char*>("captureNative"), const_cast<char*>("(JJZ)[B"), reinterpret_cast<void*>(javaCaptureBody)},
        {const_cast<char*>("restoreNative"), const_cast<char*>("(JJ[BZ)Z"), reinterpret_cast<void*>(javaRestoreBody)},
        {const_cast<char*>("adjustHealthNative"), const_cast<char*>("(JJF)Z"), reinterpret_cast<void*>(javaAdjustHealth)},
        {const_cast<char*>("updateClothingNative"), const_cast<char*>("(JJFF)Z"), reinterpret_cast<void*>(javaUpdateClothing)},
        {const_cast<char*>("updateIllnessNative"), const_cast<char*>("(JJ)Z"), reinterpret_cast<void*>(javaUpdateIllness)},
        {const_cast<char*>("coldRiskNative"), const_cast<char*>("(JJ)F"), reinterpret_cast<void*>(javaColdRisk)},
        {const_cast<char*>("updateThermalNative"), const_cast<char*>("(JJFDF)Z"), reinterpret_cast<void*>(javaUpdateThermal)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    if (bound) {
        const std::lock_guard lock(javaMutex);
        javaItems = &itemDefinitions;
    }
    return bound;
}

void publishJavaBodyDamage(const unsigned char* image, uint64_t revision) noexcept
{
    const auto* body = playerBody(image);
    const std::lock_guard lock(javaMutex);
    javaImage = body ? image : nullptr;
    javaThread = body ? GetCurrentThreadId() : 0;
    if (body) {
        std::memcpy(javaBody.data(), body, javaBody.size());
        javaRevision = revision;
    }
}

void retireJavaBodyDamage() noexcept
{
    const std::lock_guard lock(javaMutex);
    javaImage = nullptr;
    javaThread = 0;
}
}
