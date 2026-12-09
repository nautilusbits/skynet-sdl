#include "editor/mcp_text.h"

#include <cctype>
#include <cstddef>
#include <cstdio>

namespace skynet::editor::mcp_text {

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    return lower_ascii(std::string(haystack))
               .find(lower_ascii(std::string(needle))) != std::string::npos;
}

std::string trimmed(std::string text) {
    std::size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string joined(const std::vector<std::string>& words,
                   std::string_view separator) {
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i != 0) {
            text.append(separator);
        }
        text += words[i];
    }
    return text;
}

std::string pad3(int value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%03d", value);
    return text;
}

}  // namespace skynet::editor::mcp_text
