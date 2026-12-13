// Port of SkyNet.Edit/GameAssets.cs: see game_assets.h.
//
// The C# member Dragging (a hook the Assets panel called as it drew each row,
// so a drag begins there) has no counterpart in the engine's AssetSource and
// is left out. The model viewer's "Export glTF..." button is left out too: the
// editor's export_gltf is private and the model viewer always supplies the
// pane.

#include "editor/game_assets.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>


#include "retroeng/core/png_writer.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/editor/asset_preview.h"
#include "retroeng/render/renderer.h"
#include "data/game_tables.h"
#include "editor/model_viewer.h"
#include "editor/music_viewer.h"
#include "editor/sound_edits.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "audio/music_tracks.h"
#include "audio/sound_bank.h"
#include "assets/mods/material_table.h"
#include "assets/mods/mod_content.h"
#include "assets/texture_store.h"

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;

using retroeng::editor::AssetEntry;
using retroeng::editor::AssetOrigin;

constexpr const char* texture_prefix = "TEXTURE.";
constexpr const char* model_archives[] = {"MDMDOBJS.BSA", "MDMDENMS.BSA"};
constexpr const char* model_extensions[] = {".glb", ".gltf"};
constexpr const char* model_extension = ".3D";
constexpr const char* song_extension = ".HMI";

std::string three_digits(int value) {
    char text[16] = {};
    std::snprintf(text, sizeof text, "%03d", value);
    return text;
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const int left = std::tolower(static_cast<unsigned char>(a[i]));
        const int right = std::tolower(static_cast<unsigned char>(b[i]));
        if (left != right) {
            return false;
        }
    }
    return true;
}

bool starts_with_ignore_case(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           equals_ignore_case(text.substr(0, prefix.size()), prefix);
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           equals_ignore_case(text.substr(text.size() - suffix.size()), suffix);
}

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           text.substr(text.size() - suffix.size()) == suffix;
}

std::string upper_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string join(const std::vector<std::string>& words) {
    std::string text;
    for (const std::string& word : words) {
        if (!text.empty()) {
            text += ", ";
        }
        text += word;
    }
    return text;
}

bool parse_int(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }

    bool negative = false;
    std::size_t at = 0;
    if (text[0] == '-') {
        negative = true;
        at = 1;
    }
    if (at == text.size()) {
        return false;
    }

    long long result = 0;
    for (; at < text.size(); ++at) {
        if (text[at] < '0' || text[at] > '9') {
            return false;
        }
        result = result * 10 + (text[at] - '0');
        if (result > 1'000'000'000LL) {
            return false;
        }
    }
    value = static_cast<int>(negative ? -result : result);
    return true;
}

}  // namespace

GameAssets::GameAssets(formats::GameData& data,
                       retroeng::render::Renderer* renderer,
                       std::string mods_dir)
    : data_(data), renderer_(renderer), mods_dir_(std::move(mods_dir)) {}

GameAssets::~GameAssets() { forget(); }

std::string GameAssets::record_id(int bank, int record_index) {
    return three_digits(bank) + "/" + three_digits(record_index);
}

std::vector<std::string> GameAssets::kinds() const {
    return {textures, sprites, models, sounds, music, tables};
}

std::vector<AssetEntry> GameAssets::enumerate(const std::string& kind) {
    if (kind == textures || kind == sprites) {
        return records(kind);
    }
    if (kind == models) {
        return model_entries();
    }
    if (kind == sounds) {
        return sound_entries();
    }
    if (kind == music) {
        return song_entries();
    }
    if (kind == tables) {
        return table_entries();
    }
    return {};
}

std::optional<std::string> GameAssets::override_blocker(
    const AssetEntry& entry) {
    if (entry.kind == textures || entry.kind == sprites ||
        entry.kind == tables) {
        return std::nullopt;
    }
    if (entry.kind == models) {
        return no_model_export;
    }
    if (entry.kind == sounds) {
        return no_sound_path;
    }
    if (entry.kind == music) {
        return no_music_path;
    }
    return unknown_kind;
}

std::vector<std::string> GameAssets::override_asset(
    const AssetEntry& entry, const std::string& mod_folder) {
    std::pair<std::string, std::vector<std::uint8_t>> file;
    if (entry.kind == textures || entry.kind == sprites) {
        file = texture_file(entry);
    } else if (entry.kind == tables) {
        file = table_file(entry.id);
    } else {
        throw std::runtime_error(override_blocker(entry).value_or(
            unknown_kind));
    }

    const fs::path target = fs::path(mod_folder) / fs::path(file.first);
    if (!target.parent_path().empty()) {
        std::error_code error;
        fs::create_directories(target.parent_path(), error);
        if (error) {
            throw std::runtime_error("cannot create " +
                                     target.parent_path().string());
        }
    }

    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + target.string());
    }
    if (!file.second.empty()) {
        out.write(reinterpret_cast<const char*>(file.second.data()),
                  static_cast<std::streamsize>(file.second.size()));
    }
    if (!out) {
        throw std::runtime_error("cannot write " + target.string());
    }
    return {file.first};
}

// ---- texture and sprite records ----

std::pair<int, int> GameAssets::record_of(const std::string& id) {
    const std::size_t slash = id.find('/');
    int bank = 0;
    int record_number = 0;
    if (slash != std::string::npos &&
        parse_int(std::string_view(id).substr(0, slash), bank) &&
        parse_int(std::string_view(id).substr(slash + 1), record_number)) {
        return {bank, record_number};
    }
    throw std::runtime_error(id + " is not a record (BANK/RECORD)");
}

std::vector<AssetEntry> GameAssets::records(const std::string& kind) {
    const bool sprite = kind == sprites;
    std::vector<AssetEntry> entries;
    for (const int bank : banks()) {
        for (const formats::TextureStackRecord& stacked :
             bank_records(bank)) {
            if (stacked.sprite != sprite) {
                continue;
            }
            const auto [origin, mod] = origin_of(
                mods::ModContent::texture_path(stacked.bank,
                                                     stacked.index));
            const std::string group =
                std::string(texture_prefix) + three_digits(stacked.bank);
            const std::string detail =
                stacked.frames > 1
                    ? std::to_string(stacked.width) + " x " +
                          std::to_string(stacked.height) + ", " +
                          std::to_string(stacked.frames) + " frames"
                    : std::to_string(stacked.width) + " x " +
                          std::to_string(stacked.height);
            entries.emplace_back(
                kind, record_id(stacked.bank, stacked.index),
                group + " #" + three_digits(stacked.index), group, origin,
                mod, detail);
        }
    }
    return entries;
}

std::vector<int> GameAssets::banks() {
    std::vector<int> numbers;
    std::error_code error;
    fs::directory_iterator it(fs::path(data_.dir()), error);
    const fs::directory_iterator end;
    std::unordered_set<int> seen;
    for (; !error && it != end; it.increment(error)) {
        std::error_code kind_error;
        if (!it->is_regular_file(kind_error) || kind_error) {
            continue;
        }
        const std::string name = it->path().filename().string();
        if (name.size() != 11 ||
            !starts_with_ignore_case(name, texture_prefix)) {
            continue;
        }
        int number = 0;
        if (!parse_int(std::string_view(name).substr(8), number)) {
            continue;
        }
        if (number >= 0 && seen.insert(number).second) {
            numbers.push_back(number);
        }
    }
    std::sort(numbers.begin(), numbers.end());
    return numbers;
}

const std::vector<formats::TextureStackRecord>& GameAssets::bank_records(
    int bank) {
    const auto found = bank_cache_.find(bank);
    if (found != bank_cache_.end()) {
        return found->second;
    }

    std::vector<formats::TextureStackRecord> stacked;
    if (const std::optional<std::vector<std::uint8_t>> bytes =
            data_.read_loose(texture_prefix + three_digits(bank))) {
        stacked =
            formats::TextureStack::records(bank, formats::ByteSpan{*bytes});
    }
    return bank_cache_.emplace(bank, std::move(stacked)).first->second;
}

const formats::TextureStackRecord* GameAssets::record(const std::string& id) {
    const auto [bank, index] = record_of(id);
    for (const formats::TextureStackRecord& stacked : bank_records(bank)) {
        if (stacked.index == index) {
            return &stacked;
        }
    }
    return nullptr;
}

const formats::Palette& GameAssets::palette() {
    if (!palette_) {
        palette_ = data_.load_palette();
        if (!palette_) {
            throw std::runtime_error("no game palette");
        }
    }
    return *palette_;
}

std::vector<std::uint8_t> GameAssets::rgba(
    const formats::TextureStackRecord& source) {
    const formats::Palette& colours = palette();
    std::vector<std::uint8_t> pixels(source.pixels.size() * 4);
    for (std::size_t i = 0; i < source.pixels.size(); ++i) {
        const int index = source.pixels[i];
        const int colour =
            index == 0 ? formats::HazeTable::haze_index : index;
        pixels[i * 4] = colours.r(colour);
        pixels[i * 4 + 1] = colours.g(colour);
        pixels[i * 4 + 2] = colours.b(colour);
        pixels[i * 4 + 3] = index == 0 ? 0 : 255;
    }
    return pixels;
}

std::pair<std::string, std::vector<std::uint8_t>> GameAssets::texture_file(
    const AssetEntry& entry) {
    const auto [bank, index] = record_of(entry.id);
    const std::string path = mods::ModContent::texture_path(bank, index);
    if (const std::shared_ptr<retroeng::VirtualFileSystem> files =
            mods::ModContent::files()) {
        if (std::optional<std::vector<std::uint8_t>> modded =
                files->try_read_all_bytes(
                    retroeng::vfs_path::normalize(path))) {
            return {path, std::move(*modded)};
        }
    }

    const formats::TextureStackRecord* found = record(entry.id);
    if (found == nullptr) {
        throw std::runtime_error(entry.name + " is not in the data");
    }
    const std::vector<std::uint8_t> pixels = rgba(*found);
    std::string error;
    std::vector<std::uint8_t> png = retroeng::encode_png(
        found->width, found->height * found->frames,
        retroeng::PngChannels::Rgba, pixels.data(), pixels.size(),
        retroeng::DeflateLevel::Optimal, std::nullopt, &error);
    if (png.empty()) {
        throw std::runtime_error(entry.name + ": " + error);
    }

    return {path, std::move(png)};
}

// ---- models, sounds, music, tables ----

std::vector<AssetEntry> GameAssets::model_entries() {
    std::vector<AssetEntry> entries;
    for (const char* archive : model_archives) {
        if (!data_.exists(archive)) {
            continue;
        }

        const std::unique_ptr<formats::BsaArchive> opened =
            data_.open_archive(archive);
        std::vector<formats::BsaEntry> matching;
        for (const formats::BsaEntry& entry : opened->entries()) {
            if (ends_with_ignore_case(entry.name, model_extension)) {
                matching.push_back(entry);
            }
        }
        std::sort(matching.begin(), matching.end(),
                  [](const formats::BsaEntry& a, const formats::BsaEntry& b) {
                      return a.name < b.name;
                  });

        for (const formats::BsaEntry& entry : matching) {
            const std::string name =
                entry.name.substr(0, entry.name.size() - 3);
            const auto [origin, mod] = model_origin(name);
            entries.emplace_back(models, name, entry.name, archive, origin,
                                 mod, std::to_string(entry.size) + " bytes");
        }
    }
    return entries;
}

std::vector<std::string> GameAssets::model_files() {
    std::vector<std::string> files;
    for (const AssetEntry& entry : model_entries()) {
        const std::string file = entry.id + model_extension;
        const bool known = std::any_of(
            files.begin(), files.end(), [&file](const std::string& other) {
                return equals_ignore_case(other, file);
            });
        if (!known) {
            files.push_back(file);
        }
    }
    return files;
}

std::pair<AssetOrigin, std::optional<std::string>> GameAssets::model_origin(
    const std::string& name) {
    for (const char* extension : model_extensions) {
        const std::string path = "models/" + name + extension;
        const auto found = origin_of(path);
        if (found.first == AssetOrigin::Mod) {
            return found;
        }
    }
    return {AssetOrigin::Base, std::nullopt};
}

std::vector<AssetEntry> GameAssets::sound_entries() {
    if (!data_.exists(audio::SoundBank::archive)) {
        return {};
    }

    const std::unique_ptr<formats::BsaArchive> opened =
        data_.open_archive(audio::SoundBank::archive);
    std::vector<formats::BsaEntry> entries = opened->entries();
    std::sort(entries.begin(), entries.end(),
              [](const formats::BsaEntry& a, const formats::BsaEntry& b) {
                  return a.name < b.name;
              });

    std::vector<AssetEntry> listed;
    listed.reserve(entries.size());
    for (const formats::BsaEntry& entry : entries) {
        char seconds[64] = {};
        std::snprintf(seconds, sizeof seconds, "%.2f s",
                      static_cast<double>(entry.size) /
                          audio::SoundBank::raw_rate);
        const auto [origin, mod] =
            origin_of(SampleEdit::mod_path(entry.name));
        listed.emplace_back(sounds, entry.name, entry.name, std::string(),
                            origin, mod, seconds);
    }
    return listed;
}

std::vector<AssetEntry> GameAssets::song_entries() {
    std::vector<std::string> names;
    std::error_code error;
    fs::directory_iterator it(fs::path(data_.dir()), error);
    const fs::directory_iterator end;
    for (; !error && it != end; it.increment(error)) {
        std::error_code kind_error;
        if (!it->is_regular_file(kind_error) || kind_error) {
            continue;
        }
        names.push_back(
            upper_ascii(it->path().filename().string()));
    }

    std::vector<std::string> songs;
    for (const std::string& name : names) {
        if (!ends_with(name, song_extension)) {
            continue;
        }
        if ((!name.empty() && name.front() == 'T') ||
            name == audio::MusicTracks::title) {
            songs.push_back(name);
        }
    }
    std::sort(songs.begin(), songs.end());

    std::vector<AssetEntry> entries;
    entries.reserve(songs.size());
    for (const std::string& song : songs) {
        entries.emplace_back(music, song, song, std::string(),
                             AssetOrigin::Base, std::nullopt,
                             join(MusicUsage::uses(song)));
    }
    return entries;
}

std::vector<AssetEntry> GameAssets::table_entries() {
    std::vector<std::string> names(std::begin(data::table_names::all),
                                   std::end(data::table_names::all));
    std::sort(names.begin(), names.end());

    std::vector<AssetEntry> entries;
    entries.reserve(names.size());
    for (const std::string& name : names) {
        const auto [origin, mod] =
            origin_of(data::GameTables::path_of(name));
        entries.emplace_back(tables, name, name + ".json", std::string(),
                             origin, mod);
    }
    return entries;
}

std::pair<std::string, std::vector<std::uint8_t>> GameAssets::table_file(
    const std::string& name) {
    const std::string path = data::GameTables::path_of(name);
    std::optional<std::vector<std::uint8_t>> bytes;
    if (const std::shared_ptr<retroeng::VirtualFileSystem> files =
            mods::ModContent::files()) {
        bytes = files->try_read_all_bytes(retroeng::vfs_path::normalize(path));
    }
    if (!bytes) {
        bytes = data::GameTables::embedded_bytes(name);
    }
    if (!bytes) {
        throw std::runtime_error("Table " + name + " is not shipped");
    }
    return {path, std::move(*bytes)};
}

std::pair<AssetOrigin, std::optional<std::string>> GameAssets::origin_of(
    const std::string& path) {
    if (const std::shared_ptr<retroeng::VirtualFileSystem> files =
            mods::ModContent::files()) {
        if (const std::shared_ptr<retroeng::VfsMountInfo> mount =
                files->resolve(retroeng::vfs_path::normalize(path))) {
            return {AssetOrigin::Mod, mount->name};
        }
    }
    return {AssetOrigin::Base, std::nullopt};
}

// ---- what a map uses ----

std::optional<std::vector<std::string>> GameAssets::map_keys(
    const formats::MapFile& map) {
    // The model archives stay open across the props' loads (unheld, each
    // load opens its archive again).
    const formats::GameData::Hold hold(data_);
    std::unordered_set<std::string> keys;
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() == formats::MapEntityVariant::Sprite &&
            entity.sprite_index >= 0 && !entity.is_marker()) {
            add_record(keys, entity.sprite_bank(), entity.sprite_record());
        }

        if (entity.variant() != formats::MapEntityVariant::Mesh) {
            continue;
        }
        const std::string name = map.entity_name(entity);
        if (name.empty() ||
            !keys.insert(std::string(models) + ":" + name).second) {
            continue;
        }

        const std::optional<formats::Model3D> model =
            data_.load_model(name + model_extension);
        if (!model) {
            continue;
        }
        for (const formats::ModelFace& face : model->faces()) {
            if (!face.is_solid_colour()) {
                add_record(keys, face.texture_bank(), face.texture_record());
            }
        }
    }
    return std::vector<std::string>(keys.begin(), keys.end());
}

void GameAssets::add_record(std::unordered_set<std::string>& keys, int bank,
                            int record_index) {
    keys.insert(std::string(textures) + ":" +
                record_id(bank, record_index));
    keys.insert(std::string(sprites) + ":" +
                record_id(bank, record_index));
}

// ---- files on disk ----

std::optional<std::string> GameAssets::path_of(const AssetEntry& entry) {
    if (entry.origin == AssetOrigin::Mod && entry.mod) {
        if (const std::optional<std::string> in_mod = mod_path(entry)) {
            return mod_file(*entry.mod, *in_mod);
        }
    }

    if (entry.kind == textures || entry.kind == sprites) {
        return data_.path_of(texture_prefix +
                             three_digits(record_of(entry.id).first));
    }
    if (entry.kind == models) {
        return data_.path_of(entry.group);
    }
    if (entry.kind == sounds) {
        return data_.path_of(audio::SoundBank::archive);
    }
    if (entry.kind == music) {
        return data_.path_of(entry.id);
    }
    return std::nullopt;
}

std::optional<std::string> GameAssets::mod_path(const AssetEntry& entry) const {
    if (entry.kind == textures || entry.kind == sprites) {
        const auto [bank, record_number] = record_of(entry.id);
        return mods::ModContent::texture_path(bank, record_number);
    }
    if (entry.kind == models) {
        for (const char* extension : model_extensions) {
            const std::string path = "models/" + entry.id + extension;
            if (origin_of(path).first == AssetOrigin::Mod) {
                return path;
            }
        }
        return std::nullopt;
    }
    if (entry.kind == tables) {
        return data::GameTables::path_of(entry.id);
    }
    if (entry.kind == sounds) {
        return SampleEdit::mod_path(entry.id);
    }
    return std::nullopt;
}

std::optional<std::string> GameAssets::mod_file(
    const std::string& mod, const std::string& path) const {
    if (mods_dir_.empty()) {
        return std::nullopt;
    }

    const fs::path loose = fs::path(mods_dir_) / mod / fs::path(path);
    std::error_code error;
    if (fs::is_regular_file(loose, error) && !error) {
        return loose.string();
    }
    return (fs::path(mods_dir_) / (mod + ".zip")).string();
}

}  // namespace skynet::editor
