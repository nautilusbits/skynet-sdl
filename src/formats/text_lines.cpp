#include "formats/text_lines.h"

#include <cctype>

namespace skynet::formats::text_lines {

std::vector<std::string> split(ByteSpan bytes) {
    std::size_t stop = bytes.size;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (bytes[i] == 0) {
            stop = i;
            break;
        }
    }

    std::vector<std::string> lines;
    std::string current;
    for (std::size_t i = 0; i < stop; ++i) {
        const char c = static_cast<char>(bytes[i]);
        if (c == '\n') {
            lines.push_back(strip(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    lines.push_back(strip(current));
    return lines;
}

std::string strip(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    // Unsigned: bytes past 0x7F are letters (a localized CP866 text).
    const auto blank = [](char c) {
        return static_cast<unsigned char>(c) <= ' ';
    };
    while (first < last && blank(text[first])) {
        ++first;
    }
    while (last > first && blank(text[last - 1])) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

bool is_bracketed(std::string_view line) {
    return line.size() >= 1 && line.front() == '[' && line.back() == ']';
}

std::string to_lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

}  // namespace skynet::formats::text_lines
