#include "editor/material_edits.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/json.h"
#include "formats/bytes.h"
#include "assets/mods/materials.h"

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;
using retroeng::commands::Command;
using retroeng::commands::CommandArgs;
using retroeng::commands::CommandRegistry;
using retroeng::commands::CommandUsageException;
using retroeng::render::Surface;
using retroeng::render::SurfacePreset;

bool file_exists(const std::string& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path);
    }
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

void write_file(const std::string& path,
                const std::vector<std::uint8_t>& bytes) {
    const fs::path target(path);
    if (!target.parent_path().empty()) {
        fs::create_directories(target.parent_path());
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

bool same(const Surface& a, const Surface& b) {
    return a.preset == b.preset && a.roughness == b.roughness &&
           a.specular == b.specular;
}

bool same(const std::optional<Surface>& a, const std::optional<Surface>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a || same(*a, *b);
}

// C#'s "0.###": up to three decimals, trailing zeros trimmed.
std::string number_text(float value) {
    char text[64];
    std::snprintf(text, sizeof text, "%.3f", static_cast<double>(value));
    std::string out(text);
    while (!out.empty() && out.back() == '0') {
        out.pop_back();
    }
    if (!out.empty() && out.back() == '.') {
        out.pop_back();
    }
    return out;
}

std::string join(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& word : words) {
        if (!out.empty()) {
            out += ", ";
        }
        out += word;
    }
    return out;
}

// "230/014" (or "230 14"): the record a command names.
std::pair<int, int> record_of(const CommandArgs& a) {
    if (a.count() < 1) {
        throw CommandUsageException();
    }

    const std::string& word = a.word(0);
    const std::size_t slash = word.find('/');
    if (slash != std::string::npos && word.find('/', slash + 1) == std::string::npos) {
        int bank = 0;
        int record = 0;
        if (CommandArgs::try_int(std::string_view(word).substr(0, slash), bank) &&
            CommandArgs::try_int(std::string_view(word).substr(slash + 1), record)) {
            return {bank, record};
        }
    }

    throw CommandUsageException(word + " is not a record (230/014)");
}

constexpr SurfacePreset presets_in_order[] = {
    SurfacePreset::Matte,    SurfacePreset::Stone,   SurfacePreset::Concrete,
    SurfacePreset::Wood,     SurfacePreset::Metal,   SurfacePreset::Painted,
    SurfacePreset::Glass,    SurfacePreset::Emissive,
};

std::vector<std::string> preset_names() {
    std::vector<std::string> names;
    for (const SurfacePreset preset : presets_in_order) {
        names.push_back(mods::MaterialTable::name_of(preset));
    }
    names.push_back(MaterialEdits::inherit);
    return names;
}

}  // namespace

class MaterialEdits::FileCommand final
    : public retroeng::editor::UndoCommand {
public:
    FileCommand(MaterialEdits& owner, std::string path,
                std::optional<std::vector<std::uint8_t>> before,
                std::vector<std::uint8_t> after, std::string label)
        : owner_(owner),
          path_(std::move(path)),
          before_(std::move(before)),
          after_(std::move(after)),
          label_(std::move(label)) {}

    std::string label() const override { return label_; }

    void do_it() override { put(after_); }

    void undo() override { put(before_); }

    bool try_merge(const retroeng::editor::UndoCommand& next) override {
        (void)next;
        return false;
    }

private:
    void put(const std::optional<std::vector<std::uint8_t>>& bytes) {
        if (bytes) {
            write_file(path_, *bytes);
        } else {
            std::error_code error;
            fs::remove(path_, error);
        }

        mods::Materials::invalidate();
        if (owner_.changed) {
            owner_.changed();
        }
    }

    MaterialEdits& owner_;
    std::string path_;
    std::optional<std::vector<std::uint8_t>> before_;
    std::vector<std::uint8_t> after_;
    std::string label_;
};

Surface MaterialEdits::effective(int bank, int record) const {
    return mods::Materials::current(game_).resolve(bank, record);
}

std::optional<Surface> MaterialEdits::own(int bank, int record) const {
    const std::optional<mods::MaterialTable> table = read();
    if (!table) {
        return std::nullopt;
    }
    const auto found = table->textures.find({bank, record});
    return found != table->textures.end()
               ? std::optional<Surface>(found->second)
               : std::nullopt;
}

std::string MaterialEdits::set(int bank, int record,
                               std::optional<SurfacePreset> preset) {
    const std::string key = mods::MaterialTable::key(bank, record);
    if (!mod_folder) {
        return key + ": no mod to write to (File > Save As picks one)";
    }

    const std::string path =
        (fs::path(*mod_folder) / mods::MaterialTable::file_name)
            .string();
    const std::optional<std::vector<std::uint8_t>> before =
        file_exists(path)
            ? std::optional<std::vector<std::uint8_t>>(read_file(path))
            : std::nullopt;

    mods::MaterialTable table;
    if (before) {
        try {
            table = mods::MaterialTable::parse(formats::ByteSpan{*before});
        } catch (const retroeng::JsonDataException& e) {
            return key + ": " + path + " does not read (" + e.what() +
                   "); not changed";
        }
    }

    std::optional<Surface> own_surface;
    if (const auto found = table.textures.find({bank, record});
        found != table.textures.end()) {
        own_surface = found->second;
    }

    std::optional<Surface> surface;
    if (preset) {
        Surface value = own_surface ? *own_surface : Surface(*preset);
        value.preset = *preset;
        surface = value;
    }

    if (same(surface, own_surface)) {
        return key + " is " + describe(surface) + " already";
    }

    const std::vector<std::uint8_t> after =
        table.with_texture(bank, record, surface).to_json();
    const std::string label = "Material " + key + " " + describe(surface);
    retroeng::editor::UndoStack& stack =
        editor_history != nullptr ? *editor_history : history;
    stack.execute(std::make_unique<FileCommand>(*this, path, before, after,
                                                label));
    return label + " in " + path;
}

std::string MaterialEdits::describe(const std::optional<Surface>& surface) {
    if (!surface) {
        return inherit;
    }

    const Surface& s = *surface;
    std::vector<std::string> tweaks;
    if (s.roughness != 1.0f) {
        tweaks.push_back("roughness " + number_text(s.roughness));
    }
    if (s.specular != 1.0f) {
        tweaks.push_back("specular " + number_text(s.specular));
    }

    const std::string name = mods::MaterialTable::name_of(s.preset);
    if (tweaks.empty() || s.preset == SurfacePreset::Matte) {
        return name;
    }
    return name + " (" + join(tweaks) + ")";
}

void MaterialEdits::add_commands(CommandRegistry& registry) {
    const std::vector<std::string> presets = preset_names();

    Command get;
    get.name = "material.get";
    get.usage = "material.get <bank/record>";
    get.run = [this](const CommandArgs& a) {
        const auto [bank, record] = record_of(a);
        const std::optional<Surface> mine = own(bank, record);
        return mods::MaterialTable::key(bank, record) + " " +
               describe(effective(bank, record)) +
               (mine ? " (the mod's own)" : "");
    };
    get.help = "a texture record's ENHANCED material (230/014)";
    registry.add(std::move(get));

    Command set;
    set.name = "material.set";
    set.usage = "material.set <bank/record> <preset|inherit>";
    set.run = [this, presets](const CommandArgs& a) {
        const auto [bank, record] = record_of(a);
        const std::string word = a.word(1);
        if (retroeng::commands::equals_ignore_case(word, inherit)) {
            return this->set(bank, record, std::nullopt);
        }

        if (const auto preset = mods::MaterialTable::preset_of(word)) {
            return this->set(bank, record, preset);
        }
        return "No preset " + word + ": " + join(presets);
    };
    set.help =
        "sets a texture record's ENHANCED material in the save mod's "
        "materials.json";
    set.arguments = [presets](int index) {
        return index == 1 ? presets : std::vector<std::string>{};
    };
    registry.add(std::move(set));
}

std::optional<mods::MaterialTable> MaterialEdits::read() const {
    if (!mod_folder) {
        return std::nullopt;
    }

    const std::string path =
        (fs::path(*mod_folder) / mods::MaterialTable::file_name)
            .string();
    if (!file_exists(path)) {
        return std::nullopt;
    }

    try {
        return mods::MaterialTable::parse(
            formats::ByteSpan{read_file(path)});
    } catch (const retroeng::JsonDataException&) {
        return std::nullopt;
    }
}

}  // namespace skynet::editor
