// Port of SkyNet.Edit/EditorScript.cs: --script's timeline of steps.

#include "editor/editor_script.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <system_error>

namespace skynet::editor {
namespace {

std::string trim(std::string text) {
    const auto not_space = [](unsigned char c) {
        return c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\f' &&
               c != '\v';
    };
    text.erase(text.begin(),
               std::find_if(text.begin(), text.end(), not_space));
    text.erase(std::find_if(text.rbegin(), text.rend(), not_space).base(),
               text.end());
    return text;
}

/// The integer a "wait N" step's rest names, as int.TryParse with
/// NumberStyles.Integer (surrounding blanks and a sign allowed).
bool frame_count(std::string_view text, int& value) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return false;
    }
    int parsed = 0;
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    value = parsed;
    return true;
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text;
    if (!file) {
        return text;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size > 0) {
        text.resize(static_cast<std::size_t>(size));
        file.seekg(0, std::ios::beg);
        file.read(text.data(), size);
        text.resize(static_cast<std::size_t>(file.gcount()));
    }
    return text;
}

}  // namespace

EditorScript EditorScript::parse(const std::string& text) {
    std::error_code error;
    const bool is_file =
        std::filesystem::is_regular_file(text, error) && !error;
    std::string source = text;
    std::vector<std::string> parts;
    if (is_file) {
        source = read_text(text);
        std::size_t start = 0;
        while (start <= source.size()) {
            const std::size_t end = source.find('\n', start);
            parts.push_back(source.substr(
                start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
    } else {
        std::size_t start = 0;
        while (start <= source.size()) {
            const std::size_t end = source.find(';', start);
            parts.push_back(source.substr(
                start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
    }

    std::deque<std::string> steps;
    for (std::string& part : parts) {
        part = trim(std::move(part));
        if (part.empty() || part.front() == '#') {
            continue;
        }
        steps.push_back(std::move(part));
    }
    return EditorScript(std::move(steps));
}

std::vector<std::string> EditorScript::due() {
    std::vector<std::string> result;
    if (wait_ > 0) {
        --wait_;
        return result;
    }

    while (!steps_.empty()) {
        std::string step = std::move(steps_.front());
        steps_.pop_front();
        int frames = 0;
        if (step.compare(0, 5, "wait ") == 0 && step.size() >= 5 &&
            frame_count(std::string_view(step).substr(5), frames)) {
            wait_ = std::max(frames - 1, 0);
            break;
        }
        result.push_back(std::move(step));
    }

    return result;
}

}  // namespace skynet::editor
