#include "formats/briefing.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

#include "formats/text_lines.h"

namespace skynet::formats {
namespace {

bool starts_with_percent(std::string_view line) {
    return line.rfind("%%%%", 0) == 0;
}

std::string join(const std::vector<std::string>& parts) {
    std::string text;
    for (const std::string& part : parts) {
        if (!text.empty()) {
            text.push_back(' ');
        }
        text += part;
    }
    return text;
}

/// Godot's String.is_valid_int: an optional sign, then decimal digits only.
bool try_int(std::string_view text, int& value) {
    std::size_t i = 0;
    const bool negative = !text.empty() && text[0] == '-';
    if (!text.empty() && (text[0] == '+' || text[0] == '-')) {
        i = 1;
    }
    if (i >= text.size()) {
        return false;
    }
    std::uint64_t magnitude = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        magnitude = magnitude * 10 +
                    static_cast<std::uint64_t>(text[i] - '0');
        if (magnitude > static_cast<std::uint64_t>(
                            std::numeric_limits<int>::max()) +
                            1ULL) {
            return false;
        }
    }
    constexpr std::uint64_t max_plus_one =
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()) + 1ULL;
    if (negative) {
        if (magnitude > max_plus_one) {
            return false;
        }
        value = static_cast<int>(-static_cast<std::int64_t>(magnitude));
        return true;
    }
    if (magnitude > max_plus_one - 1ULL) {
        return false;
    }
    value = static_cast<int>(magnitude);
    return true;
}

/// Entries of one section: text between the header and %%%%, split on ####,
/// tag lines dropped.
std::vector<std::string> entries(const std::vector<std::string>& text,
                                 std::string_view header,
                                 bool keep_blank = false) {
    std::vector<std::string> out;
    std::vector<std::string> buf;
    bool inside = false;
    for (const std::string& line : text) {
        if (!inside) {
            if (line == header) {
                inside = true;
            }
            continue;
        }
        if (starts_with_percent(line)) {
            break;
        }
        if (line == "####") {
            if (!buf.empty() || keep_blank) {
                out.push_back(join(buf));
                buf.clear();
            }
            continue;
        }
        if (line.empty() || text_lines::is_bracketed(line)) {
            continue;
        }
        buf.push_back(line);
    }
    if (!buf.empty()) {
        out.push_back(join(buf));
    }
    return out;
}

std::string parse_objectives(const std::vector<std::string>& text) {
    std::vector<std::string> out;
    bool inside = false;
    for (const std::string& line : text) {
        if (!inside) {
            if (line == "[EN]") {
                inside = true;
            }
            continue;
        }
        if (starts_with_percent(line)) {
            break;
        }
        if (line == "####" || line.empty() ||
            text_lines::is_bracketed(line)) {
            continue;
        }
        out.push_back(line);
    }
    return text_lines::strip(join(out));
}

std::vector<BriefingLine> dialogue(const std::vector<std::string>& text) {
    std::vector<BriefingLine> lines;
    std::vector<std::string> buf;
    bool inside = false;
    int speaker = 3;
    for (const std::string& line : text) {
        if (!inside) {
            if (line == "[BR]") {
                inside = true;
            }
            continue;
        }
        if (starts_with_percent(line)) {
            break;
        }
        if (line == "####") {
            if (!buf.empty()) {
                lines.push_back(BriefingLine{speaker, join(buf)});
                buf.clear();
            }
            continue;
        }
        if (line.empty()) {
            continue;
        }
        if (text_lines::is_bracketed(line)) {
            const std::string tag =
                line.size() >= 2 ? line.substr(1, line.size() - 2)
                                 : std::string();
            if (tag.empty() || tag[0] == 'v' || tag[0] == 'V') {
                continue;
            }
            if (tag.find('.') != std::string::npos) {
                break;
            }
            int value = 0;
            if (try_int(tag, value)) {
                speaker = value;
            }
            continue;
        }
        buf.push_back(line);
    }
    return lines;
}

int parse_picture(const std::vector<std::string>& text) {
    for (const char* header : {"[EN]", "[BR]"}) {
        bool inside = false;
        for (const std::string& line : text) {
            if (!inside) {
                inside = line == header;
                continue;
            }
            if (starts_with_percent(line)) {
                break;
            }
            if (line.empty()) {
                continue;
            }
            if (text_lines::is_bracketed(line)) {
                int value = 0;
                if (try_int(std::string_view(line).substr(1, line.size() - 2),
                            value)) {
                    return value;
                }
                continue;
            }
            break;
        }
    }
    return -1;
}

}  // namespace

int Briefing::objective_count() const {
    int count = 0;
    for (const auto& section : mission_texts_) {
        count += static_cast<int>(section.size());
    }
    return count;
}

Briefing Briefing::parse(ByteSpan bytes) {
    const std::vector<std::string> text = text_lines::split(bytes);
    Briefing briefing;
    briefing.objectives_ = parse_objectives(text);
    briefing.lines_ = dialogue(text);

    for (int i = 1; i <= mission_sections; ++i) {
        const std::string header = "[M" + std::to_string(i) + "]";
        briefing.mission_texts_[static_cast<std::size_t>(i - 1)] =
            entries(text, header, true);
        // The title is the first non-blank entry, unlike the objective list
        // above, which keeps the blanks.
        const std::vector<std::string> titled = entries(text, header);
        briefing.missions_[static_cast<std::size_t>(i - 1)] =
            titled.empty() ? std::string() : titled.front();
    }

    for (int i = 1; i <= hint_sections; ++i) {
        const std::string header = "[G" + std::to_string(i) + "]";
        const std::vector<std::string> found = entries(text, header);
        briefing.hints_[static_cast<std::size_t>(i - 1)] =
            found.empty() ? std::string() : found.front();
    }

    for (const std::string& entry : entries(text, "[TA]")) {
        std::size_t start = 0;
        while (start <= entry.size()) {
            std::size_t end = entry.find(' ', start);
            if (end == std::string::npos) {
                end = entry.size();
            }
            const std::string word =
                text_lines::strip(std::string_view(entry).substr(
                    start, end - start));
            if (!word.empty()) {
                briefing.tactical_.push_back(word);
            }
            if (end == entry.size()) {
                break;
            }
            start = end + 1;
        }
    }

    briefing.picture_ = parse_picture(text);
    return briefing;
}

}  // namespace skynet::formats
