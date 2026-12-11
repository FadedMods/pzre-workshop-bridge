#include "craft_recipes.hpp"
#include "lua_skills.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace pzre {
namespace {
constexpr std::string_view whitespace = " \t\r\n";

std::string_view trim(std::string_view text)
{
    const auto start = text.find_first_not_of(whitespace);
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(whitespace) - start + 1);
}

std::string_view takeWord(std::string_view& text)
{
    const auto end = text.find_first_of(whitespace);
    auto word = text.substr(0, end);
    text = end == text.npos ? std::string_view{} : trim(text.substr(end));
    return word;
}

bool word(std::string_view text)
{
    return !text.empty() && text.find_first_of(" \t\r\n{}[]=,;|") == text.npos &&
        text.find('\0') == text.npos;
}

bool equalAscii(std::string_view a, std::string_view b)
{
    const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

std::string_view takeList(std::string_view& text)
{
    const auto close = text.find(']');
    if (text.empty() || text.front() != '[' || close == text.npos)
        return {};
    const auto values = trim(text.substr(1, close - 1));
    text = trim(text.substr(close + 1));
    return values;
}

template<class Convert>
std::optional<std::string> encodeList(std::string_view text, Convert convert)
{
    std::string values;
    for (;;) {
        const auto split = text.find(';');
        const auto value = trim(text.substr(0, split));
        if (!word(value))
            return {};
        auto encoded = convert(value);
        if (!encoded || !word(*encoded))
            return {};
        if (!values.empty())
            values += ';';
        values += *encoded;
        if (split == text.npos)
            return values;
        text.remove_prefix(split + 1);
    }
}

std::optional<std::string> tagName(std::string_view value)
{
    std::string tag(value);
    for (char& ch : tag)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
    const auto colon = tag.find(':');
    // The baker stores craft tags by their local token, including mod tags.
    return colon == tag.npos ? tag : tag.substr(colon + 1);
}

std::optional<float> positiveAmount(std::string_view text)
{
    if (text.empty())
        return std::nullopt;
    float value = 0.f;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
        std::isfinite(value) && value > 0 ? std::optional{value} : std::nullopt;
}

std::optional<std::string> encodeRule(std::string_view text, bool input, const CraftItemResolver& items,
    bool& hasUnsupportedAmounts)
{
    const auto kind = takeWord(text);
    const bool fluid = kind == "-fluid" || kind == "+fluid";
    if (kind != "item" && !(input && fluid))
        return {};
    const auto amount = takeWord(text);
    const auto range = amount.find(':');
    const auto baseAmount = positiveAmount(amount.substr(0, range));
    if (!baseAmount ||
        (range != amount.npos && (!input || fluid || !positiveAmount(amount.substr(range + 1)))))
        return {};

    const auto item = [&](std::string_view value) -> std::optional<std::string> {
        if (input && value == "*")
            return std::string(value);
        if (!input && value.substr(0, 7) == "mapper:" && word(value.substr(7)))
            return std::string(value);
        const auto colon = value.find(':');
        if (!items)
            return std::nullopt;
        if (colon == value.npos) {
            const auto resolved = items(value);
            if (resolved)
                return std::optional{std::string(*resolved)};
            return word(value) ? std::optional{std::string(value)} : std::nullopt;
        }
        if (!input)
            return std::nullopt;
        const auto quantity = positiveAmount(value.substr(0, colon));
        const auto token = value.substr(colon + 1);
        const auto resolved = items(token);
        if (!quantity || (!resolved && !word(token)))
            return std::nullopt;
        const auto name = resolved ? std::string(*resolved) : std::string(token);
        // A shared row amount covers every alternative. A different count is stored
        // on that alternative as count:Item so the recipe can still be applied.
        hasUnsupportedAmounts |= range != amount.npos;
        if (*quantity == *baseAmount)
            return name;
        return std::to_string(static_cast<int>(*quantity)) + ":" + name;
    };
    std::string selector;
    if (input) {
        const bool tags = !fluid && text.substr(0, 5) == "tags[";
        const bool categories = fluid && text.substr(0, 11) == "categories[";
        text.remove_prefix(tags ? 4 : categories ? 10 : 0);
        const auto list = takeList(text);
        auto values = tags ? encodeList(list, tagName) :
            fluid ? encodeList(list, [](std::string_view token) { return std::optional{token}; }) :
            encodeList(list, item);
        if (!values)
            return {};
        selector = tags ? "tags:" : categories ? "categories:" : "";
        selector += *values;
    } else {
        const auto value = item(takeWord(text));
        if (!value || !word(*value))
            return {};
        selector = *value;
    }

    std::string_view mode = fluid ? (kind == "-fluid" ? "exact" : "mixture") : "normal";
    std::string flags = "-", mappers = "-";
    bool hasMode = false;
    while (!text.empty()) {
        if (text.substr(0, 6) == "flags[" && flags == "-") {
            text.remove_prefix(5);
            const auto list = takeList(text);
            const auto values = encodeList(list, [](std::string_view token) { return std::optional{token}; });
            if (!values)
                return {};
            flags = "flags:" + *values;
        } else if (input && !fluid && text.substr(0, 8) == "mappers[" && mappers == "-") {
            text.remove_prefix(7);
            const auto list = takeList(text);
            const auto values = encodeList(list, [](std::string_view token) { return std::optional{token}; });
            if (!values)
                return {};
            mappers = "mappers:" + *values;
        } else if (input && !fluid && text.substr(0, 5) == "mode:" && !hasMode) {
            text.remove_prefix(5);
            mode = takeWord(text);
            if (mode != "normal" && mode != "keep" && mode != "destroy")
                return {};
            hasMode = true;
        } else {
            return {};
        }
    }
    std::string row = input ? (fluid ? "in fluid " : "in item ") : "out item ";
    row += amount;
    if (input) {
        row += ' ';
        row += mode;
    }
    row += ' ';
    row += selector;
    row += ' ';
    row += flags;
    if (input) {
        row += ' ';
        row += mappers;
    }
    return row;
}

std::optional<int> timeValue(std::string_view value)
{
    if (!value.empty() && value.front() == '+')
        value.remove_prefix(1);
    if (value.empty())
        return {};
    int time = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), time);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size() && time >= 0 ?
        std::optional{time} : std::nullopt;
}
}

std::optional<std::vector<CraftSkillRequirement>> parseCraftSkillRequirements(std::string_view text)
{
    std::vector<CraftSkillRequirement> levels;
    text = trim(text);
    if (text == "-")
        return levels;
    while (!text.empty()) {
        const auto split = text.find(';');
        const auto entry = text.substr(0, split);
        const auto separator = entry.find(':');
        if (separator == entry.npos)
            return {};
        const auto id = nativeSkillId(trim(entry.substr(0, separator)));
        const auto level = timeValue(trim(entry.substr(separator + 1)));
        if (id == 0 || !level)
            return {};
        if (*level > 0)
            levels.push_back({id, {}, static_cast<float>(*level)});
        text = split == text.npos ? std::string_view{} : trim(text.substr(split + 1));
    }
    return levels;
}

std::optional<CraftRecipePatch> parseCraftRecipePatch(std::string_view patch, const CraftItemResolver& items,
    bool* hasUnsupportedAmounts)
{
    if (hasUnsupportedAmounts)
        *hasUnsupportedAmounts = false;
    auto body = trim(patch);
    if (body.size() < 3 || body.front() != '{' || body.back() != '}')
        return {};
    body = trim(body.substr(1, body.size() - 2));
    CraftRecipePatch result;
    bool unsupported = false;
    while (!body.empty()) {
        const auto next = body.find_first_of("={,}");
        if (next == body.npos)
            return {};
        const auto key = trim(body.substr(0, next));
        const char separator = body[next];
        body = trim(body.substr(next + 1));
        if (separator == '=') {
            const auto comma = body.find(',');
            const auto value = trim(body.substr(0, comma));
            if (equalAscii(key, "time") && !result.time) {
                result.time = timeValue(value);
                if (!result.time)
                    return {};
            } else if (equalAscii(key, "SkillRequired") && !result.skills) {
                result.skills = parseCraftSkillRequirements(value);
                if (!result.skills)
                    return {};
            } else {
                // Stock scripts carry keys this host does not model (NeedToBeLearn, OnCreate, Tags).
                // Skip the value, including commas nested in braces, and keep inputs and outputs.
                int depth = 0;
                size_t index = 0;
                for (; index < body.size(); ++index) {
                    const char ch = body[index];
                    if (ch == '{' || ch == '[')
                        ++depth;
                    else if ((ch == '}' || ch == ']') && depth > 0)
                        --depth;
                    else if (ch == ',' && depth == 0)
                        break;
                }
                body = index >= body.size() ? std::string_view{} : trim(body.substr(index + 1));
                continue;
            }
            body = comma == body.npos ? std::string_view{} : trim(body.substr(comma + 1));
            continue;
        }
        const bool input = equalAscii(key, "inputs");
        const size_t side = input ? 0 : 1;
        const auto close = body.find('}');
        if (separator != '{' || close == body.npos || (!input && !equalAscii(key, "outputs")) || result.rules[side])
            return {};
        auto& rows = result.rules[side].emplace();
        auto rules = trim(body.substr(0, close));
        while (!rules.empty()) {
            const auto comma = rules.find(',');
            auto encoded = encodeRule(trim(rules.substr(0, comma)), input, items, unsupported);
            if (!encoded)
                return {};
            rows.push_back(std::move(*encoded));
            rules = comma == rules.npos ? std::string_view{} : trim(rules.substr(comma + 1));
        }
        body = trim(body.substr(close + 1));
        if (!body.empty() && body.front() == ',')
            body = trim(body.substr(1));
    }
    if (unsupported) {
        if (hasUnsupportedAmounts)
            *hasUnsupportedAmounts = true;
        return std::nullopt;
    }
    return result.time || result.skills || result.rules[0] || result.rules[1] ? std::optional{std::move(result)} : std::nullopt;
}
}
