#include "editor/table_sources.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace skynet::editor {
namespace detail {
namespace {

std::string trim(std::string_view text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end &&
           std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }
    while (end > start &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(start, end - start));
}

// long.TryParse(NumberText, NumberStyles.Integer, InvariantCulture): the
// number text of a JSON number holds no white space or plus sign, and a
// decimal point or an exponent makes it no whole number.
bool parse_long(std::string_view text, long long& value) {
    const std::string input = trim(text);
    if (input.empty() || input.front() == '+') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const long long parsed = std::strtoll(input.c_str(), &end, 10);
    if (end != input.c_str() + input.size() || errno == ERANGE) {
        return false;
    }
    value = parsed;
    return true;
}

}  // namespace

std::string combine_path(const std::string& folder,
                         std::string_view relative) {
    if (folder.empty()) {
        return std::string(relative);
    }
    const char last = folder.back();
    if (last == '/' || last == '\\') {
        return folder + std::string(relative);
    }
    return folder + "/" + std::string(relative);
}

bool file_exists(const std::string& path) {
    std::error_code code;
    return std::filesystem::is_regular_file(std::filesystem::path(path), code);
}

std::string read_text_file(const std::string& path) {
    std::ifstream stream(std::filesystem::path(path), std::ios::binary);
    if (!stream) {
        throw std::runtime_error(path + ": cannot read the file");
    }
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    if (stream.bad()) {
        throw std::runtime_error(path + ": cannot read the file");
    }
    return text;
}

void write_text_file(const std::string& path, std::string_view text) {
    std::ofstream stream(std::filesystem::path(path),
                         std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error(path + ": cannot write the file");
    }
    if (!text.empty()) {
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
    stream.close();
    if (!stream) {
        throw std::runtime_error(path + ": cannot write the file");
    }
}

void create_parent_directory(const std::string& path) {
    const std::filesystem::path parent =
        std::filesystem::path(path).parent_path();
    if (parent.empty()) {
        return;
    }
    std::error_code code;
    std::filesystem::create_directories(parent, code);
    if (code) {
        throw std::runtime_error(parent.string() + ": " + code.message());
    }
}

void remove_file(const std::string& path) {
    std::error_code code;
    std::filesystem::remove(std::filesystem::path(path), code);
    if (code) {
        throw std::runtime_error(path + ": " + code.message());
    }
}

CellKind cell_kind_of(const retroeng::JsonItem& value) {
    if (value.kind() == retroeng::JsonKind::String) {
        return CellKind::Text;
    }
    if (value.kind() == retroeng::JsonKind::Number) {
        // C#: !TryInt(out _) && !long.TryParse(NumberText, out _) -> Float.
        int whole = 0;
        long long wide = 0;
        if (!value.try_int(whole) && !parse_long(value.number_text(), wide)) {
            return CellKind::Float;
        }
    }
    return CellKind::Int;
}

std::string write_table_json(std::string_view name,
                             const std::vector<GridColumn>& columns,
                             const std::vector<Row>& rows) {
    std::vector<std::string> lines;
    lines.reserve(rows.size());
    for (const Row& row : rows) {
        std::string line = "    {";
        for (std::size_t i = 0; i < columns.size(); ++i) {
            if (i != 0) {
                line += ", ";
            }
            line += "\"";
            line += columns[i].key;
            line += "\": ";
            line += TableGrid::json_of(row.at(i)).to_string();
        }
        line += "}";
        lines.push_back(std::move(line));
    }

    std::string text = "{\n  \"table\": \"";
    text += name;
    text += "\",\n  \"rows\": [\n";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) {
            text += ",\n";
        }
        text += lines[i];
    }
    text += "\n  ]\n}\n";
    return text;
}

bool same_row(const Row& a, const Row& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!TableGrid::same(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace detail

const CellComparer& CellComparer::instance() {
    static const CellComparer comparer;
    return comparer;
}

bool CellComparer::operator()(const CellValue& a, const CellValue& b) const {
    return TableGrid::same(a, b);
}

std::size_t CellComparer::operator()(const CellValue& value) const {
    // Numbers hash by value, so 1 and 1.0 hash alike (TableGrid::same says
    // they are the same cell); null hashes as 0, as the C# class did.
    if (const long long* whole = std::get_if<long long>(&value)) {
        return std::hash<double>{}(static_cast<double>(*whole));
    }
    if (const double* real = std::get_if<double>(&value)) {
        return std::hash<double>{}(*real);
    }
    if (const std::string* text = std::get_if<std::string>(&value)) {
        return std::hash<std::string>{}(*text);
    }
    return 0;
}

}  // namespace skynet::editor
