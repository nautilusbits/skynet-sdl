#include "editor/model_replace.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/json.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/table_grid.h"
#include "assets/mods/robot_replacement.h"

namespace skynet::editor {
namespace {

using retroeng::JsonDataException;
using retroeng::JsonItem;
using retroeng::JsonWriter;

constexpr const char* folder = "models/";
constexpr const char* glb_extension = ".glb";
constexpr const char* sidecar_extension = ".json";
constexpr const char* sprite_folder = "models/sprites";

bool is_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

std::string trim(std::string_view text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && is_space(text[start])) {
        ++start;
    }
    while (end > start && is_space(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(start, end - start));
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           equals_ignore_case(text.substr(text.size() - suffix.size()), suffix);
}

/// The C# Path.GetExtension: the last dot after the last separator, the empty
/// string when there is none (or it ends the name).
std::string extension_of(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || dot + 1 == path.size()) {
        return {};
    }
    const std::size_t separator = path.find_last_of("/\\");
    if (separator != std::string::npos && dot < separator) {
        return {};
    }
    return path.substr(dot);
}

std::string file_name_of(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}

bool file_exists(const std::string& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path);
    }
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    std::vector<std::uint8_t> bytes;
    bytes.reserve(text.size());
    for (const char c : text) {
        bytes.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
    }
    return bytes;
}

void write_file(const std::string& path,
                const std::vector<std::uint8_t>& bytes) {
    const std::filesystem::path target(path);
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path());
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
}

void delete_file(const std::string& path) {
    std::error_code error;
    std::filesystem::remove(path, error);
    if (error) {
        throw std::runtime_error("cannot delete " + path + ": " +
                                 error.message());
    }
}

std::string join(const std::vector<std::string>& parts,
                 const std::string& separator) {
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            text += separator;
        }
        text += parts[i];
    }
    return text;
}

/// A float as the shortest double that writes as the float's shortest
/// round-trip digits (System.Text.Json writes a float's digits, the engine's
/// writer only doubles).
double shortest_float(float value) {
    char buffer[64];
    const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (written.ec == std::errc()) {
        double shortest = 0.0;
        const auto read = std::from_chars(buffer, written.ptr, shortest);
        if (read.ec == std::errc() && read.ptr == written.ptr) {
            return shortest;
        }
    }
    return static_cast<double>(value);
}

void write_float(JsonWriter& writer, const char* name, float value) {
    writer.write_number(name, shortest_float(value));
}

void write_float_value(JsonWriter& writer, float value) {
    writer.write_number_value(shortest_float(value));
}

void write_vector(JsonWriter& writer, const char* name,
                  const retroeng::Vec3& vector) {
    writer.write_property_name(name);
    writer.write_start_array();
    write_float_value(writer, vector.x);
    write_float_value(writer, vector.y);
    write_float_value(writer, vector.z);
    writer.write_end_array();
}

/// The fit as the sidecar spells it.
const char* fit_name(mods::ModelFit fit) {
    switch (fit) {
        case mods::ModelFit::None:
            return "none";
        case mods::ModelFit::Height:
            return "height";
        case mods::ModelFit::Width:
            return "width";
        case mods::ModelFit::Box:
            return "box";
        case mods::ModelFit::Stretch:
            return "stretch";
    }
    return "height";
}

/// The align as the sidecar spells it.
const char* align_name(mods::ModelAlign align) {
    switch (align) {
        case mods::ModelAlign::Centre:
            return "centre";
        case mods::ModelAlign::Origin:
            return "origin";
        case mods::ModelAlign::Base:
            return "base";
    }
    return "base";
}

/// Sorted frames as runs: [0, 2, 3, 4] -> "0", "2-4" (a range at most
/// ModelSidecar::max_frame_range long, as the game takes).
std::vector<std::pair<std::string, bool>> runs(
    const std::vector<int>& frames) {
    std::vector<int> sorted = frames;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    std::vector<std::pair<std::string, bool>> result;
    std::size_t i = 0;
    while (i < sorted.size()) {
        std::size_t end = i;
        while (end + 1 < sorted.size() &&
               sorted[end + 1] == sorted[end] + 1 &&
               end + 1 - i <
                   static_cast<std::size_t>(
                       mods::ModelSidecar::max_frame_range)) {
            ++end;
        }
        if (end - i >= 2) {
            result.emplace_back(
                std::to_string(sorted[i]) + "-" + std::to_string(sorted[end]),
                true);
            i = end + 1;
            continue;
        }
        result.emplace_back(std::to_string(sorted[i]), false);
        ++i;
    }
    return result;
}

void write_frames(JsonWriter& writer, const char* name,
                  const std::vector<int>& frames, bool all) {
    if (all) {
        writer.write_string(name, "all");
        return;
    }
    writer.write_property_name(name);
    writer.write_start_array();
    for (const auto& run : runs(frames)) {
        if (run.second) {
            writer.write_string_value(run.first);
            continue;
        }
        writer.write_number_value(std::stoi(run.first));
    }
    writer.write_end_array();
}

/// Whether a sidecar key is free text the editor keeps.
bool is_free_text(const std::string& key) {
    return key == "comment" || key == "source" || key == "licence" ||
           key == "license";
}

/// An int in the C# NumberStyles.None sense: decimal digits only (no sign, no
/// white space), within int's range.
bool parse_int_none(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    long long parsed = 0;
    const auto read =
        std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (read.ec != std::errc() || read.ptr != text.data() + text.size() ||
        parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

}  // namespace

// Files set (or deleted: null) together, put back together.
class ModelReplace::FilesEdit final : public retroeng::editor::UndoCommand {
public:
    FilesEdit(std::string label, const std::string& mod_folder,
              const std::vector<std::pair<
                  std::string,
                  std::optional<std::vector<std::uint8_t>>>>& files,
              std::function<void()> changed)
        : label_(std::move(label)), changed_(std::move(changed)) {
        entries_.reserve(files.size());
        for (const auto& file : files) {
            Entry entry;
            entry.path = on_disk(mod_folder, file.first);
            if (file_exists(entry.path)) {
                entry.before = read_file(entry.path);
            }
            entry.after = file.second;
            entries_.push_back(std::move(entry));
        }
    }

    std::string label() const override { return label_; }

    void do_it() override { write(true); }

    void undo() override { write(false); }

    bool try_merge(const retroeng::editor::UndoCommand&) override {
        return false;
    }

private:
    struct Entry {
        std::string path;
        std::optional<std::vector<std::uint8_t>> before;
        std::optional<std::vector<std::uint8_t>> after;
    };

    void write(bool use_after) {
        for (const Entry& entry : entries_) {
            const std::optional<std::vector<std::uint8_t>>& chosen =
                use_after ? entry.after : entry.before;
            if (!chosen) {
                delete_file(entry.path);
                continue;
            }
            write_file(entry.path, *chosen);
        }
        if (changed_) {
            changed_();
        }
    }

    std::string label_;
    std::vector<Entry> entries_;
    std::function<void()> changed_;
};

std::string ModelReplace::name_of(const std::string& model) {
    return ends_with_ignore_case(model, ".3D")
               ? model.substr(0, model.size() - 3)
               : model;
}

std::string ModelReplace::glb_path(const std::string& model,
                                   ModelTarget target) {
    return std::string(folder) + name_of(model) +
           (target == ModelTarget::Robot
                ? mods::RobotReplacement::suffix
                : "") +
           glb_extension;
}

std::string ModelReplace::sidecar_path(const std::string& model) {
    return std::string(folder) + name_of(model) + sidecar_extension;
}

std::vector<std::string> ModelReplace::paths(const std::string& model,
                                             ModelTarget target) {
    if (target == ModelTarget::Prop) {
        return {glb_path(model, target), sidecar_path(model)};
    }
    return {glb_path(model, target)};
}

bool ModelReplace::has(const std::string& mod_folder,
                       const std::string& model, ModelTarget target) {
    return file_exists(on_disk(mod_folder, glb_path(model, target)));
}

mods::ModelSidecar ModelReplace::default_sidecar(int dos_frames) {
    mods::ModelSidecar sidecar = mods::ModelSidecar::defaults();
    if (dos_frames > 1) {
        sidecar.frames.clear();
        sidecar.all_frames = true;
    }
    return sidecar;
}

std::string ModelReplace::replace(retroeng::editor::UndoStack& history,
                                  const std::string& mod_folder,
                                  const std::string& model,
                                  ModelTarget target, const std::string& glb,
                                  int dos_frames,
                                  std::function<void()> changed) {
    std::vector<std::uint8_t> bytes = checked(glb, target);
    std::vector<std::pair<std::string, std::optional<std::vector<std::uint8_t>>>>
        files;
    files.emplace_back(glb_path(model, target), std::move(bytes));

    const std::string sidecar = on_disk(mod_folder, sidecar_path(model));
    if (target == ModelTarget::Prop && !file_exists(sidecar)) {
        files.emplace_back(sidecar_path(model),
                           sidecar_json(default_sidecar(dos_frames)));
    }

    const std::string label =
        std::string("Replace ") +
        (target == ModelTarget::Robot ? "robot" : "model") + " " +
        name_of(model);
    history.execute(std::make_unique<FilesEdit>(label, mod_folder, files,
                                                std::move(changed)));

    std::vector<std::string> written;
    written.reserve(files.size());
    for (const auto& file : files) {
        written.push_back(file.first);
    }
    return name_of(model) + " -> " + join(written, " + ");
}

std::string ModelReplace::remove(retroeng::editor::UndoStack& history,
                                 const std::string& mod_folder,
                                 const std::string& model, ModelTarget target,
                                 std::function<void()> changed) {
    std::vector<std::string> there;
    for (const std::string& path : paths(model, target)) {
        if (file_exists(on_disk(mod_folder, path))) {
            there.push_back(path);
        }
    }
    if (there.empty()) {
        return name_of(model) + ": the mod has no replacement";
    }

    std::vector<std::pair<std::string, std::optional<std::vector<std::uint8_t>>>>
        files;
    files.reserve(there.size());
    for (const std::string& path : there) {
        files.emplace_back(path, std::nullopt);
    }
    const std::string label =
        "Remove replacement of " + name_of(model);
    history.execute(std::make_unique<FilesEdit>(label, mod_folder, files,
                                                std::move(changed)));
    return name_of(model) + ": removed " + join(there, ", ");
}

std::optional<mods::ModelSidecar> ModelReplace::read_sidecar(
    const std::string& mod_folder, const std::string& model) {
    if (!has(mod_folder, model, ModelTarget::Prop)) {
        return std::nullopt;
    }
    const std::string path = on_disk(mod_folder, sidecar_path(model));
    return file_exists(path) ? mods::ModelSidecar::parse(read_file(path))
                             : mods::ModelSidecar::defaults();
}

std::string ModelReplace::set_sidecar(
    retroeng::editor::UndoStack& history, const std::string& mod_folder,
    const std::string& model, const mods::ModelSidecar& sidecar,
    std::function<void()> changed) {
    const std::string path = on_disk(mod_folder, sidecar_path(model));
    const std::optional<std::vector<std::uint8_t>> existing =
        file_exists(path) ? std::make_optional(read_file(path)) : std::nullopt;
    std::vector<std::uint8_t> bytes = sidecar_json(sidecar, existing);
    mods::ModelSidecar::parse(bytes);

    std::vector<std::pair<std::string, std::optional<std::vector<std::uint8_t>>>>
        files;
    files.emplace_back(sidecar_path(model), std::move(bytes));
    history.execute(std::make_unique<FilesEdit>(
        "Edit " + sidecar_path(model), mod_folder, files, std::move(changed)));
    return sidecar_path(model) + " written";
}

std::pair<std::string, std::string> ModelReplace::sprite(
    TableGrid& grid, retroeng::editor::UndoStack& history,
    const std::string& mod_folder, const std::string& sprite,
    const std::string& glb) {
    const std::string model = copy_in(glb, mod_folder);
    return {set_row(grid, history, sprite, model), model};
}

std::string ModelReplace::remove_sprite(TableGrid& grid,
                                        retroeng::editor::UndoStack& history,
                                        const std::string& sprite) {
    return grid.revert_row(history, sprite);
}

std::vector<std::uint8_t> ModelReplace::sidecar_json(
    const mods::ModelSidecar& sidecar,
    const std::optional<std::vector<std::uint8_t>>& existing) {
    JsonWriter writer(true, "\n");
    writer.write_start_object();
    write_vector(writer, "rotation", sidecar.rotation);
    writer.write_string("fit", fit_name(sidecar.fit));
    write_float(writer, "scale", sidecar.scale);
    writer.write_string("align", align_name(sidecar.align));
    write_vector(writer, "offset", sidecar.offset);
    write_frames(writer, "frames", sidecar.frames, sidecar.all_frames);
    if (!sidecar.frame_models.empty()) {
        writer.write_property_name("frameModels");
        writer.write_start_array();
        for (const mods::ModelSidecar::FrameModel& frame :
             sidecar.frame_models) {
            writer.write_start_object();
            writer.write_string("model", frame.model);
            write_frames(writer, "frames", frame.frames, frame.all);
            writer.write_end_object();
        }
        writer.write_end_array();
    }

    // The keys the game passes over, from a sidecar already there.
    std::vector<retroeng::JsonMember> free_text;
    if (existing && !existing->empty()) {
        try {
            const JsonItem root = JsonItem::parse(
                std::string_view(
                    reinterpret_cast<const char*>(existing->data()),
                    existing->size()),
                true);
            for (const retroeng::JsonMember& member :
                 root.as_object().members()) {
                if (is_free_text(member.first)) {
                    free_text.push_back(member);
                }
            }
        } catch (const JsonDataException&) {
            // A sidecar that does not read keeps no free text.
            free_text.clear();
        }
    }
    for (const retroeng::JsonMember& member : free_text) {
        writer.write_property_name(member.first);
        member.second->write_to(writer);
    }
    writer.write_end_object();

    std::string text = writer.take_text();
    text.push_back('\n');
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

std::string ModelReplace::frames_text(const std::vector<int>& frames,
                                      bool all) {
    if (all) {
        return "all";
    }
    std::vector<std::string> items;
    for (const auto& run : runs(frames)) {
        items.push_back(run.first);
    }
    return join(items, ", ");
}

std::pair<std::vector<int>, bool> ModelReplace::parse_frames(
    std::string_view text) {
    const std::string word = trim(text);
    std::string json;
    if (equals_ignore_case(word, "all")) {
        json = "\"all\"";
    } else {
        std::vector<std::string> items;
        std::size_t start = 0;
        while (start <= word.size()) {
            std::size_t end = word.find(',', start);
            if (end == std::string::npos) {
                end = word.size();
            }
            const std::string item = trim(
                std::string_view(word).substr(start, end - start));
            if (!item.empty()) {
                items.push_back(item);
            }
            if (end == word.size()) {
                break;
            }
            start = end + 1;
        }

        std::vector<std::string> written;
        written.reserve(items.size());
        for (const std::string& item : items) {
            bool digits_or_dash = true;
            for (const char c : item) {
                if ((c < '0' || c > '9') && c != '-') {
                    digits_or_dash = false;
                    break;
                }
            }
            if (digits_or_dash && item.find('-') != std::string::npos) {
                written.push_back("\"" + item + "\"");
                continue;
            }
            int number = 0;
            if (parse_int_none(item, number)) {
                written.push_back(std::to_string(number));
                continue;
            }
            throw std::invalid_argument(
                "frames '" + item +
                "' (numbers and \"first-last\" ranges, or \"all\")");
        }
        json = "[" + join(written, ",") + "]";
    }

    const mods::ModelSidecar sidecar =
        mods::ModelSidecar::parse("{\"frames\": " + json + "}");
    return {sidecar.frames, sidecar.all_frames};
}

std::vector<std::uint8_t> ModelReplace::checked(const std::string& glb,
                                                ModelTarget target) {
    if (!equals_ignore_case(extension_of(glb), glb_extension)) {
        throw std::runtime_error(file_name_of(glb) + " is not a .glb");
    }

    std::vector<std::uint8_t> bytes = read_file(glb);
    try {
        if (target == ModelTarget::Robot) {
            retroeng::Gltf::load_animated(bytes);
        } else {
            retroeng::Gltf::load(bytes);
        }
    } catch (const std::exception& error) {
        throw std::runtime_error(file_name_of(glb) + " does not read (" +
                                 error.what() + ")");
    }
    return bytes;
}

std::string ModelReplace::on_disk(const std::string& mod_folder,
                                  const std::string& path) {
    return (std::filesystem::path(mod_folder) / std::filesystem::path(path))
        .string();
}

std::string ModelReplace::copy_in(const std::string& glb,
                                  const std::string& mod_folder) {
    if (!equals_ignore_case(extension_of(glb), glb_extension)) {
        throw std::runtime_error(file_name_of(glb) + " is not a .glb");
    }

    const std::string name = file_name_of(glb);
    const std::string target =
        on_disk(mod_folder, std::string(sprite_folder) + "/" + name);
    const std::string source_path =
        std::filesystem::absolute(std::filesystem::path(glb))
            .lexically_normal()
            .string();
    const std::string target_path =
        std::filesystem::absolute(std::filesystem::path(target))
            .lexically_normal()
            .string();
    if (equals_ignore_case(source_path, target_path)) {
        return name;
    }

    const std::filesystem::path parent =
        std::filesystem::path(target).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent);
    }
    std::filesystem::copy_file(glb, target,
                               std::filesystem::copy_options::overwrite_existing);
    return name;
}

std::string ModelReplace::set_row(TableGrid& grid,
                                  retroeng::editor::UndoStack& history,
                                  const std::string& sprite,
                                  const std::string& model) {
    Row row;
    if (const Row* old = grid.row(sprite)) {
        row = *old;
    } else {
        row = Row{CellValue{sprite}, CellValue{model}, CellValue{0.0},
                  CellValue{0.0}, CellValue{0.0}, CellValue{0.0},
                  CellValue{0.0}};
    }

    int model_column = -1;
    const std::vector<GridColumn>& columns = grid.columns();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].key == "model") {
            model_column = static_cast<int>(i);
            break;
        }
    }
    if (model_column < 0) {
        throw std::runtime_error("sprite_models has no model column");
    }
    const std::size_t at = static_cast<std::size_t>(model_column);
    if (row.size() <= at) {
        row.resize(at + 1);
    }
    row[at] = model;
    return grid.put(history, std::move(row));
}

}  // namespace skynet::editor
