#include "editor/sound_edits.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/vfs_path.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"
#include "audio/sound_bank.h"
#include "audio/sound_mods.h"
#include "assets/mods/mod_content.h"

namespace skynet::editor {
namespace {

bool equals_ignore_case(std::string_view left, std::string_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
}

std::string extension_of(const std::string& path) {
    return std::filesystem::path(path).extension().string();
}

std::string file_name(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}

std::vector<std::uint8_t> read_bytes(const std::string& path) {
    std::ifstream stream(std::filesystem::path(path), std::ios::binary);
    if (!stream) {
        throw std::runtime_error(path + ": cannot read the file");
    }
    std::vector<std::uint8_t> bytes(
        (std::istreambuf_iterator<char>(stream)),
        std::istreambuf_iterator<char>());
    if (stream.bad()) {
        throw std::runtime_error(path + ": cannot read the file");
    }
    return bytes;
}

void write_bytes(const std::string& path,
                 const std::vector<std::uint8_t>& bytes) {
    detail::create_parent_directory(path);
    std::ofstream stream(std::filesystem::path(path),
                         std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error(path + ": cannot write the file");
    }
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    stream.close();
    if (!stream) {
        throw std::runtime_error(path + ": cannot write the file");
    }
}

void delete_file(const std::string& path) {
    std::error_code code;
    std::filesystem::remove(std::filesystem::path(path), code);
    if (code) {
        throw std::runtime_error(path + ": " + code.message());
    }
}

/// One file's contents set, or put back (nullopt: no file).
class FileEdit final : public retroeng::editor::UndoCommand {
public:
    FileEdit(std::string label, std::string path,
             std::optional<std::vector<std::uint8_t>> before,
             std::vector<std::uint8_t> after, std::function<void()> changed)
        : label_(std::move(label)),
          path_(std::move(path)),
          before_(std::move(before)),
          after_(std::move(after)),
          changed_(std::move(changed)) {}

    std::string label() const override { return label_; }

    void do_it() override { write(after_); }

    void undo() override { write(before_); }

    bool try_merge(const retroeng::editor::UndoCommand& /*next*/) override {
        return false;
    }

private:
    void write(const std::optional<std::vector<std::uint8_t>>& bytes) {
        if (bytes) {
            write_bytes(path_, *bytes);
        } else {
            delete_file(path_);
        }
        if (changed_) {
            changed_();
        }
    }

    std::string label_;
    std::string path_;
    std::optional<std::vector<std::uint8_t>> before_;
    std::vector<std::uint8_t> after_;
    std::function<void()> changed_;
};

double number_of(const CellValue& cell) {
    if (const long long* whole = std::get_if<long long>(&cell)) {
        return static_cast<double>(*whole);
    }
    if (const double* real = std::get_if<double>(&cell)) {
        return *real;
    }
    return 0.0;
}

Row cells_of(const data::SoundEventRow& row) {
    return Row{row.sample, row.volume, row.range, row.pitch,
               static_cast<long long>(row.priority), row.loop ? 1LL : 0LL};
}

std::vector<Row> cells_of(const std::vector<data::SoundEventRow>& rows) {
    std::vector<Row> cells;
    cells.reserve(rows.size());
    for (const data::SoundEventRow& row : rows) {
        cells.push_back(cells_of(row));
    }
    return cells;
}

}  // namespace

// ---- SampleEdit ----

std::string SampleEdit::mod_path(std::string_view sample) {
    return audio::SoundMods::path_of(sample);
}

std::optional<SampleEdit::Modded> SampleEdit::modded(
    std::string_view sample) {
    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        mods::ModContent::files();
    if (!files) {
        return std::nullopt;
    }

    const audio::EffectiveSample effective =
        audio::SoundMods::effective(
            files.get(), sample,
            [](std::string_view) -> std::optional<std::vector<std::uint8_t>> {
                return std::nullopt;
            });
    if (!effective.sound ||
        effective.origin == audio::SoundMods::dos) {
        return std::nullopt;
    }

    const std::string path = retroeng::vfs_path::normalize(mod_path(sample));
    for (const std::shared_ptr<retroeng::VfsMountInfo>& mount :
         files->mounts()) {
        // The mod the effective sample came from (C# StartsWith, ordinal).
        if (effective.origin.rfind(mount->name + ":", 0) != 0) {
            continue;
        }
        std::optional<std::vector<std::uint8_t>> bytes =
            mount->mount->try_read_all_bytes(path);
        if (bytes) {
            return Modded{effective.sound, effective.origin,
                          std::move(*bytes)};
        }
    }
    return std::nullopt;
}

std::string SampleEdit::replace(retroeng::editor::UndoStack& history,
                                const std::string& mod_folder,
                                const std::string& sample,
                                const std::string& wav,
                                std::function<void()> changed) {
    if (!equals_ignore_case(extension_of(wav), ".wav")) {
        throw std::runtime_error(file_name(wav) + " is not a .wav");
    }

    // Checked as the game decodes it: PCM 8 or 16 bits, mono or stereo.
    const std::vector<std::uint8_t> bytes = read_bytes(wav);
    if (!audio::SoundBank::decode_wav(bytes)) {
        throw std::runtime_error(file_name(wav) +
                                 " is not PCM 8/16-bit mono or stereo");
    }

    const std::string target =
        detail::combine_path(mod_folder, mod_path(sample));
    std::optional<std::vector<std::uint8_t>> before;
    if (detail::file_exists(target)) {
        before = read_bytes(target);
    }

    history.execute(std::make_unique<FileEdit>("Replace sound " + sample,
                                               target, std::move(before),
                                               bytes, std::move(changed)));
    return sample + " -> " + mod_path(sample);
}

// ---- SoundSettingsSource ----

const std::vector<GridColumn>& SoundSettingsSource::fixed_columns() {
    static const std::vector<GridColumn> columns = [] {
        std::vector<GridColumn> fixed;
        fixed.emplace_back(sample, CellKind::Text,
                           std::vector<GridChoice>{}, true);
        fixed.emplace_back(volume, CellKind::Float);
        fixed.emplace_back(range, CellKind::Float);
        fixed.emplace_back(pitch, CellKind::Float);
        fixed.emplace_back(priority, CellKind::Int);
        fixed.emplace_back(loop, CellKind::Choice,
                           std::vector<GridChoice>{
                               GridChoice{0LL, "no"},
                               GridChoice{1LL, "yes"},
                           });
        return fixed;
    }();
    return columns;
}

int SoundSettingsSource::column_of(std::string_view key) {
    const std::vector<GridColumn>& fixed = fixed_columns();
    for (std::size_t i = 0; i < fixed.size(); ++i) {
        if (fixed[i].key == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string SoundSettingsSource::key_of(std::string_view sample) {
    return data::SoundEventRow::key_of(sample);
}

Row SoundSettingsSource::new_row(std::string_view sample) {
    return cells_of(data::SoundEventRow::make_default(key_of(sample)));
}

data::SoundEventRow SoundSettingsSource::row_of(const Row& row) {
    const std::string* name =
        row.empty() ? nullptr : std::get_if<std::string>(&row[0]);
    return data::SoundEventRow{
        name != nullptr ? *name : std::string(),
        number_of(row.size() > 1 ? row[1] : CellValue{}),
        number_of(row.size() > 2 ? row[2] : CellValue{}),
        number_of(row.size() > 3 ? row[3] : CellValue{}),
        static_cast<int>(number_of(row.size() > 4 ? row[4] : CellValue{})),
        number_of(row.size() > 5 ? row[5] : CellValue{}) != 0.0};
}

const std::string& SoundSettingsSource::name() const {
    static const std::string name = table_name;
    return name;
}

std::string SoundSettingsSource::path_of(const std::string& folder) const {
    return detail::combine_path(folder, data::GameTables::path_of(table_name));
}

LoadedTable SoundSettingsSource::load(
    retroeng::VirtualFileSystem* under,
    const std::optional<std::string>& folder) const {
    const data::TableFile<std::vector<data::SoundEventRow>> table =
        data::GameTables::layer(table_name, data::table_schemas::sounds(),
                                audio::SoundMods::base(), under);
    auto own = table;
    if (folder) {
        const std::string file = path_of(*folder);
        if (detail::file_exists(file)) {
            own = data::table_schemas::sounds().apply(
                table, retroeng::JsonItem::parse(detail::read_text_file(file)));
        }
    }
    return LoadedTable{cells_of(table.rows), cells_of(own.rows)};
}

std::vector<std::string> SoundSettingsSource::save(
    const std::string& folder, const std::vector<Row>& base_rows,
    const std::vector<Row>& rows) const {
    const std::string relative = data::GameTables::path_of(table_name);
    const std::string path = path_of(folder);
    std::map<std::string, const Row*, std::less<>> under;
    for (const Row& base_row : base_rows) {
        under.emplace(TableGrid::key_of(base_row), &base_row);
    }

    std::vector<const Row*> changed;
    for (const Row& row : rows) {
        const auto found = under.find(TableGrid::key_of(row));
        if (found == under.end() ||
            !detail::same_row(*found->second, row)) {
            changed.push_back(&row);
        }
    }

    if (changed.empty()) {
        if (!detail::file_exists(path)) {
            return {};
        }
        detail::remove_file(path);
        return {relative + " (removed)"};
    }

    // One row a line, loop a JSON bool; checked as the game reads it before
    // anything is written.
    const std::vector<GridColumn>& fixed = fixed_columns();
    std::vector<std::string> lines;
    lines.reserve(changed.size());
    for (const Row* row : changed) {
        std::string line = "    {";
        for (std::size_t i = 0; i < fixed.size(); ++i) {
            if (i != 0) {
                line += ", ";
            }
            line += "\"";
            line += fixed[i].key;
            line += "\": ";
            if (fixed[i].key == loop) {
                const CellValue cell = i < row->size() ? (*row)[i] : CellValue{};
                line += number_of(cell) != 0.0 ? "true" : "false";
            } else {
                line += TableGrid::json_of(i < row->size() ? (*row)[i]
                                                           : CellValue{})
                            .to_string();
            }
        }
        line += "}";
        lines.push_back(std::move(line));
    }

    std::string text = "{\n  \"table\": \"";
    text += table_name;
    text += "\",\n  \"rows\": [\n";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) {
            text += ",\n";
        }
        text += lines[i];
    }
    text += "\n  ]\n}\n";

    try {
        (void)data::table_schemas::sounds().apply(
            audio::SoundMods::base(),
            retroeng::JsonItem::parse(text));
    } catch (const std::exception& e) {
        throw std::runtime_error("Table " + std::string(table_name) + ": " +
                                 e.what());
    }

    detail::create_parent_directory(path);
    detail::write_text_file(path, text);
    return {relative};
}

}  // namespace skynet::editor
