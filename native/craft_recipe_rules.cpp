#include "item_definition.hpp"
#include "craft_recipe_rules.hpp"
#include "runtime.hpp"
#include <charconv>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace pzre {
namespace {
constexpr int64_t maxRows = 65536;
constexpr size_t itemFluidOffset = 0x90;
constexpr size_t itemTagsOffset = 0x98;
constexpr size_t inputStride = 0x68;
constexpr size_t outputStride = 0x14;
constexpr size_t mapperStride = 0x68;

struct Slice {
    const unsigned char* data;
    int64_t count;
};

struct OdinString {
    const char* data;
    int64_t size;
};

template<class T> T load(const unsigned char* data)
{
    T value{};
    std::memcpy(&value, data, sizeof value);
    return value;
}

Slice slice(const unsigned char* header, size_t stride)
{
    if (!readable(header, sizeof(Slice)))
        return {};
    const auto data = load<Slice>(header);
    if (data.count <= 0 || data.count > maxRows || !readable(data.data, static_cast<size_t>(data.count) * stride))
        return {};
    return data;
}

std::string_view nativeString(const unsigned char* address)
{
    const auto text = load<OdinString>(address);
    return text.size > 0 && text.size < 4096 && readable(text.data, static_cast<size_t>(text.size)) ?
        std::string_view(text.data, static_cast<size_t>(text.size)) : std::string_view{};
}

std::string_view trim(std::string_view value)
{
    constexpr std::string_view separators = " \t\r\n";
    const auto start = value.find_first_not_of(separators);
    return start == value.npos ? std::string_view{} : value.substr(start, value.find_last_not_of(separators) - start + 1);
}

std::string_view takeWord(std::string_view& text)
{
    const auto end = text.find_first_of(" \t\r\n");
    const auto word = text.substr(0, end);
    text = end == text.npos ? std::string_view{} : trim(text.substr(end));
    return word;
}

template<class Callback> void splitList(std::string_view values, char separator, Callback next)
{
    while (!values.empty() && values != "-") {
        const auto end = values.find(separator);
        next(trim(values.substr(0, end)));
        if (end == values.npos)
            break;
        values.remove_prefix(end + 1);
    }
}

template<class Callback> void bakedMappings(std::string_view block, std::string_view mapper, Callback found)
{
    splitList(block, '\n', [&](std::string_view row) {
        if (takeWord(row) != "map" || takeWord(row) != mapper)
            return;
        const auto output = takeWord(row);
        const auto input = takeWord(row);
        if (!output.empty() && !input.empty())
            found(output, input);
    });
}

using Names = std::vector<std::string>;

class ItemNames {
public:
    ItemNames() = default;
    explicit ItemNames(const CraftItemRegistry& registry) : items(slice(registry.items, nativeItemDefinitionStride())) {}

    std::string_view name(uint16_t index) const
    {
        return index < items.count ? nativeString(items.data + nativeItemDefinitionStride() * index) : std::string_view{};
    }

    void add(std::string_view value)
    {
        if (!value.empty() && seen.insert(value).second)
            names.emplace_back(value);
    }

    void addIds(const unsigned char* header)
    {
        const auto ids = slice(header, sizeof(uint16_t));
        for (int64_t i = 0; i < ids.count; ++i)
            add(name(load<uint16_t>(ids.data + sizeof(uint16_t) * i)));
    }

    void addTag(CraftItemRegistry& registry, uint16_t tag)
    {
        if (const auto* matches = registry.itemsTagged(tag)) {
            for (const auto index : *matches)
                add(name(index));
        }
    }

    void addAll(bool fluidOnly)
    {
        for (int64_t i = 0; i < items.count; ++i) {
            if (!fluidOnly || load<uint16_t>(items.data + i * nativeItemDefinitionStride() + itemFluidOffset))
                add(name(static_cast<uint16_t>(i)));
        }
    }

    Names names;

private:
    Slice items{};
    std::unordered_set<std::string_view> seen;
};

std::optional<uint16_t> tagIndex(const CraftItemRegistry& registry, std::string_view name)
{
    const auto table = slice(registry.tags, sizeof(OdinString));
    for (int64_t i = 0; i < table.count; ++i) {
        if (nativeString(table.data + sizeof(OdinString) * i) == name)
            return static_cast<uint16_t>(i);
    }
    return {};
}

float bakedAmount(std::string_view text)
{
    if (text.empty())
        return 0;
    float value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value) ? value : 0;
}

struct BakedRule {
    CraftRecipeSide side;
    std::string_view kind;
    std::string_view quantity;
    std::string_view mode;
    std::string_view selector;
    std::string_view flags;
};

std::optional<BakedRule> bakedFields(std::string_view row)
{
    row = trim(row);
    const auto kind = takeWord(row);
    if (kind != "in" && kind != "out")
        return {};
    const bool input = kind == "in";
    BakedRule result{input ? CraftRecipeSide::Inputs : CraftRecipeSide::Outputs, takeWord(row), takeWord(row),
        input ? takeWord(row) : std::string_view{}, takeWord(row), takeWord(row)};
    if ((result.kind != "item" && result.kind != "fluid") || result.quantity.empty() || result.selector.empty() ||
        (input && (result.mode.empty() || result.flags.empty() || takeWord(row).empty())))
        return {};
    return result;
}

const unsigned char* nativeRule(const unsigned char* recipe, CraftRecipeSide side, size_t index)
{
    const bool input = side == CraftRecipeSide::Inputs;
    const size_t size = input ? inputStride : outputStride;
    const auto list = slice(recipe + (input ? 0x118 : 0x128), size);
    return index < static_cast<size_t>(list.count) ? list.data + index * size : nullptr;
}

const unsigned char* outputMapper(const unsigned char* recipe, const unsigned char* output)
{
    const auto index = load<int16_t>(output + 0xe);
    if (index < 0)
        return nullptr;
    const auto mappers = slice(recipe + 0x138, mapperStride);
    return index < mappers.count ? mappers.data + index * mapperStride : nullptr;
}
}

const std::vector<uint16_t>* CraftItemRegistry::itemsTagged(uint16_t tag)
{
    const auto definitions = slice(items, nativeItemDefinitionStride());
    if (definitions.data != indexedItems || definitions.count != indexedCount) {
        taggedItems.clear();
        for (int64_t i = 0; i < definitions.count; ++i) {
            const auto rowTags = slice(definitions.data + nativeItemDefinitionStride() * i + itemTagsOffset, sizeof(uint16_t));
            for (int64_t j = 0; j < rowTags.count; ++j)
                taggedItems[load<uint16_t>(rowTags.data + sizeof(uint16_t) * j)].push_back(static_cast<uint16_t>(i));
        }
        indexedItems = definitions.data;
        indexedCount = definitions.count;
    }
    const auto found = taggedItems.find(tag);
    return found != taggedItems.end() ? &found->second : nullptr;
}

std::optional<CraftRecipeSide> bakedCraftRuleSide(std::string_view row)
{
    const auto fields = bakedFields(row);
    return fields ? std::optional{fields->side} : std::nullopt;
}

std::optional<CraftRecipeRule> readBakedCraftRule(std::string_view row, std::string_view block,
    const CraftItemResolver& resolve, CraftItemRegistry& registry, bool withItems)
{
    const auto fields = bakedFields(row);
    if (!fields)
        return {};
    CraftRecipeRule rule;
    const auto range = fields->quantity.find(':');
    rule.amount = bakedAmount(fields->quantity.substr(0, range));
    rule.maximum = range == row.npos ? rule.amount : bakedAmount(fields->quantity.substr(range + 1));
    rule.keep = fields->mode == "keep";
    rule.destroy = fields->mode == "destroy";
    rule.fluid = fields->kind == "fluid";
    bool fluidOnly = false;
    if (fields->flags.substr(0, 6) == "flags:") {
        splitList(fields->flags.substr(6), ';', [&](std::string_view flag) {
            rule.itemCount |= flag == "ItemCount";
            rule.tool |= flag == "ToolLeft" || flag == "ToolRight";
            fluidOnly |= flag == "ItemIsFluid";
        });
    }
    const auto selector = fields->selector;
    rule.mapped = fields->side == CraftRecipeSide::Outputs && selector.substr(0, 7) == "mapper:";
    if (fields->side == CraftRecipeSide::Inputs && !rule.fluid)
        splitList(selector, ';', [&](auto item) { rule.acceptsAnyItem |= item == "*"; });
    if (!withItems || rule.fluid)
        return rule;

    ItemNames choices(registry);
    const auto addName = [&](std::string_view name) {
        if (resolve)
            choices.add(resolve(name).value_or(std::string_view{}));
    };
    if (rule.mapped) {
        bakedMappings(block, selector.substr(7), [&](auto output, auto input) {
            addName(output == "default" ? input : output);
        });
    } else if (rule.acceptsAnyItem) {
        choices.addAll(fluidOnly);
    } else if (selector.substr(0, 5) == "tags:") {
        splitList(selector.substr(5), ';', [&](auto tag) {
            if (const auto id = tagIndex(registry, tag))
                choices.addTag(registry, *id);
        });
    } else {
        splitList(selector, ';', addName);
    }
    rule.items = std::move(choices.names);
    return rule;
}

std::optional<std::vector<std::string>> bakedCraftMapperInputs(std::string_view row, std::string_view block,
    const CraftItemResolver& resolve, std::string_view result)
{
    const auto fields = bakedFields(row);
    if (!fields || fields->side != CraftRecipeSide::Outputs || fields->selector.substr(0, 7) != "mapper:" || !resolve)
        return {};
    ItemNames choices;
    bool found = false;
    bakedMappings(block, fields->selector.substr(7), [&](auto output, auto input) {
        if (output != "default" && resolve(output) == result) {
            found = true;
            splitList(input, ';', [&](auto name) {
                if (const auto id = resolve(name))
                    choices.add(*id);
            });
        }
    });
    return found ? std::optional{std::move(choices.names)} : std::nullopt;
}

std::optional<CraftRecipeRule> readNativeCraftRule(const unsigned char* recipe, CraftRecipeSide side,
    size_t index, CraftItemRegistry& registry, bool withItems)
{
    const auto* row = nativeRule(recipe, side, index);
    if (!row)
        return {};
    CraftRecipeRule rule;
    const auto maximum = load<float>(row + 4);
    const auto minimum = load<float>(row + 8);
    if (!std::isfinite(maximum) || !std::isfinite(minimum))
        return {};
    rule.maximum = maximum;
    rule.amount = minimum == 0 ? maximum : minimum;
    rule.fluid = row[0] != 0;
    if (side == CraftRecipeSide::Inputs) {
        const auto flags = load<uint64_t>(row + 0x30);
        rule.itemCount = (flags & (1ull << 8)) != 0;
        rule.tool = (flags & ((1ull << 27) | (1ull << 28))) != 0;
        rule.keep = row[0xc] != 0;
        rule.destroy = row[0xd] != 0;
        rule.acceptsAnyItem = !rule.fluid && row[0xe] != 0;
        if (withItems && !rule.fluid) {
            ItemNames choices(registry);
            if (rule.acceptsAnyItem) {
                choices.addAll((flags & (1ull << 17)) != 0);
            } else {
                choices.addIds(row + 0x10);
                const auto tags = slice(row + 0x20, sizeof(uint16_t));
                for (int64_t i = 0; i < tags.count; ++i)
                    choices.addTag(registry, load<uint16_t>(tags.data + sizeof(uint16_t) * i));
            }
            rule.items = std::move(choices.names);
        }
    } else {
        const auto* mapper = outputMapper(recipe, row);
        rule.mapped = mapper != nullptr;
        if (withItems && !rule.fluid) {
            ItemNames choices(registry);
            const auto product = load<uint16_t>(row + 0xc);
            if (product)
                choices.add(choices.name(static_cast<uint16_t>(product - 1)));
            if (mapper) {
                choices.addIds(mapper + 0x18);
                if (mapper[0x12])
                    choices.add(choices.name(load<uint16_t>(mapper + 0x10)));
            }
            rule.items = std::move(choices.names);
        }
    }
    return rule;
}

std::optional<std::vector<std::string>> nativeCraftMapperInputs(const unsigned char* recipe, size_t index,
    const CraftItemRegistry& registry, std::string_view result)
{
    const auto* row = nativeRule(recipe, CraftRecipeSide::Outputs, index);
    const auto* mapper = row ? outputMapper(recipe, row) : nullptr;
    if (!mapper)
        return {};
    const auto outputs = slice(mapper + 0x18, sizeof(uint16_t));
    const auto inputs = slice(mapper + 0x40, sizeof(Slice));
    if (outputs.count != inputs.count)
        return {};
    ItemNames choices(registry);
    bool found = false;
    for (int64_t i = 0; i < outputs.count; ++i) {
        if (choices.name(load<uint16_t>(outputs.data + sizeof(uint16_t) * i)) == result) {
            found = true;
            choices.addIds(inputs.data + sizeof(Slice) * i);
        }
    }
    return found ? std::optional{std::move(choices.names)} : std::nullopt;
}
}
