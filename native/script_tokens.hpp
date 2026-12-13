#pragma once
#include <string_view>

namespace pzre {
class ScriptTokens {
public:
    explicit ScriptTokens(std::string_view source) : text(source)
    {
        if (source.compare(0, 3, "\xef\xbb\xbf") == 0)
            text.remove_prefix(3);
    }

    std::string_view next()
    {
        skipSpace();
        if (text.empty())
            return {};
        constexpr std::string_view punctuation = "{}=,;";
        size_t length = 1;
        if (text.front() == '"') {
            while (length < text.size()) {
                const char ch = text[length++];
                if (ch == '"')
                    break;
                if (ch == '\\' && length < text.size())
                    ++length;
            }
        } else if (punctuation.find(text.front()) == std::string_view::npos) {
            const size_t end = text.find_first_of("{}=,; \t\r\n");
            length = end == std::string_view::npos ? text.size() : end;
        }
        const auto token = text.substr(0, length);
        text.remove_prefix(length);
        return token;
    }

    void skipBlock()
    {
        size_t depth = 1;
        for (auto token = next(); !token.empty(); token = next()) {
            if (token == "{")
                ++depth;
            else if (token == "}" && --depth == 0)
                break;
        }
    }

private:
    std::string_view text;

    void skipSpace()
    {
        while (!text.empty()) {
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) {
                text = {};
                return;
            }
            text.remove_prefix(first);
            if (text.compare(0, 2, "//") == 0) {
                const auto end = text.find('\n');
                text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
            } else if (text.compare(0, 2, "/*") == 0) {
                const auto end = text.find("*/", 2);
                text.remove_prefix(end == std::string_view::npos ? text.size() : end + 2);
            } else {
                return;
            }
        }
    }
};
}
