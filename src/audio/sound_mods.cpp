#include "audio/sound_mods.h"

#include <exception>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"
#include "audio/sound_bank.h"

namespace skynet::audio {

using skynet::data::GameTables;
using skynet::data::SoundEventRow;
using skynet::data::TableFile;
namespace table_names = skynet::data::table_names;
namespace table_schemas = skynet::data::table_schemas;

namespace {

/// The mods' files, as ModContent::files() reports them; none until ModContent
/// is ported.
std::shared_ptr<retroeng::VirtualFileSystem> mounted_files() {
    return nullptr;
}

std::string upper_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return result;
}

}  // namespace

SoundMods::SoundMods(FilesFn files, TablesFn tables)
    : files_(std::move(files)), tables_(std::move(tables)) {}

SoundMods& SoundMods::mounted() {
    static SoundMods instance(
        [] { return mounted_files(); },
        [] { return GameTables::mods(); });
    return instance;
}

std::shared_ptr<retroeng::VirtualFileSystem> SoundMods::files() const {
    return files_ ? files_() : nullptr;
}

TableFile<std::vector<SoundEventRow>> SoundMods::base() {
    TableFile<std::vector<SoundEventRow>> file;
    file.table = table_names::sounds;
    file.source = "mod rule";
    file.tool = "SoundMods";
    return file;
}

std::vector<SoundEventRow> SoundMods::rows(
    retroeng::VirtualFileSystem* mods) {
    return GameTables::layer(table_names::sounds, table_schemas::sounds(),
                             base(), mods)
        .rows;
}

std::string SoundMods::path_of(std::string_view sample) {
    return std::string(folder) + SoundEventRow::key_of(sample) + extension;
}

EffectiveSample SoundMods::effective(
    retroeng::VirtualFileSystem* mods, std::string_view sample,
    const std::function<std::optional<std::vector<std::uint8_t>>(
        std::string_view)>& dos_reader) {
    const std::string path = retroeng::vfs_path::normalize(path_of(sample));
    if (mods != nullptr) {
        for (const auto& mount : mods->mounts()) {
            const std::optional<std::vector<std::uint8_t>> bytes =
                mount->mount->try_read_all_bytes(path);
            if (!bytes) {
                continue;
            }

            if (std::shared_ptr<retroeng::audio::Sound> sound =
                    SoundBank::decode_wav(*bytes)) {
                return EffectiveSample{std::move(sound),
                                       mount->name + ":" + path};
            }

            retroeng::Log::warn(
                "Mods", mount->name + ":" + path +
                            " is not PCM WAV (8 or 16 bits); " +
                            std::string(sample) + " stays DOS's");
            break;
        }
    }

    std::optional<std::vector<std::uint8_t>> raw;
    if (dos_reader) {
        raw = dos_reader(sample);
    }
    return EffectiveSample{raw ? SoundBank::decode(sample, *raw) : nullptr,
                           dos};
}

SoundEventRow SoundMods::event(std::string_view sample) {
    const auto& rows = current();
    const std::string key = SoundEventRow::key_of(sample);
    const auto found = rows.find(key);
    return found != rows.end() ? found->second : SoundEventRow::make_default("");
}

const std::unordered_map<std::string, SoundEventRow>& SoundMods::current() {
    retroeng::VirtualFileSystem* mods = nullptr;
    if (tables_) {
        mods = tables_().get();
    }
    if (loaded_ && loaded_->tables == mods) {
        return loaded_->rows;
    }

    Loaded loaded;
    loaded.tables = mods;
    loaded.rows = load(mods);
    loaded_ = std::move(loaded);
    return loaded_->rows;
}

std::unordered_map<std::string, SoundEventRow> SoundMods::load(
    retroeng::VirtualFileSystem* mods) {
    std::unordered_map<std::string, SoundEventRow> rows;
    if (mods == nullptr) {
        return rows;
    }

    try {
        for (const SoundEventRow& row : SoundMods::rows(mods)) {
            rows[upper_ascii(SoundEventRow::key_of(row.sample))] = row;
        }
    } catch (const std::exception& error) {
        retroeng::Log::warn("Mods", std::string(error.what()) +
                                        "; sounds play as DOS's");
        return {};
    }

    if (!rows.empty()) {
        retroeng::Log::info("Mods", "Table " + std::string(table_names::sounds) +
                                        ": " + std::to_string(rows.size()) +
                                        " samples play changed");
    }

    return rows;
}

}  // namespace skynet::audio
