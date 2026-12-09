// Port of SkyNet.Game/Enhanced/IrradianceFiles.cs (see the header).

#include "render/enhanced/irradiance_files.h"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <new>
#include <system_error>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/core/sha256.h"
#include "formats/game_data.h"
#include "world/baking/block_store.h"
#include "world/baking/map_block.h"
#include "render/enhanced/irradiance_scene.h"

namespace skynet::enhanced {

namespace {

namespace fs = std::filesystem;
using retroeng::render::IrradianceVolume;

/// Hex digits kept of a hash.
constexpr std::size_t hash_length = 16;
constexpr const char* log_area = "Render";
constexpr const char* temp_suffix = ".tmp";

// IrradianceVolume::to_bytes's layout: the header, the grid's sizes in it, a
// probe's bytes.
constexpr std::size_t header_size = 36;
constexpr std::size_t sizes_offset = 24;
constexpr std::size_t probe_size = 25;
constexpr int axes = 3;

std::string hash(const std::uint8_t* bytes, std::size_t size) {
    return retroeng::sha256_hex(bytes, size).substr(0, hash_length);
}

std::string name_of(const fs::path& file) { return file.filename().u8string(); }

std::string map_folder(int map) {
    char name[16];
    std::snprintf(name, sizeof(name), "MAP.%03d", map);
    return name;
}

std::int32_t int_at(const std::uint8_t* bytes) {
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>(bytes[0]) |
        static_cast<std::uint32_t>(bytes[1]) << 8 |
        static_cast<std::uint32_t>(bytes[2]) << 16 |
        static_cast<std::uint32_t>(bytes[3]) << 24);
}

/// The header's grid against the file's length and the game's bake limits: a
/// cut, bad or crafted file never allocates its grid.
bool size_matches(std::ifstream& stream, std::uintmax_t length) {
    std::array<std::uint8_t, header_size> header{};
    if (length < header_size ||
        !stream.read(reinterpret_cast<char*>(header.data()), header_size)) {
        return false;
    }

    std::uintmax_t probes = 1;
    for (int axis = 0; axis < axes; ++axis) {
        const std::int32_t size =
            int_at(header.data() + sizes_offset + axis * sizeof(std::int32_t));
        if (size < IrradianceVolume::min_probes_per_axis ||
            size > IrradianceVolume::max_probes_per_axis) {
            return false;
        }
        probes *= static_cast<std::uintmax_t>(size);
    }

    return probes <= static_cast<std::uintmax_t>(IrradianceScene::probe_budget) &&
           length == header_size + probes * probe_size;
}

bool ends_with_ci(const std::string& text, const std::string& end) {
    if (text.size() < end.size()) {
        return false;
    }
    for (std::size_t i = 0; i < end.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(text[text.size() - end.size() + i]);
        const unsigned char b = static_cast<unsigned char>(end[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

bool is_bake(const fs::path& file) {
    const std::string name = file.filename().u8string();
    return ends_with_ci(name, IrradianceFiles::extension) ||
           ends_with_ci(name, std::string(IrradianceFiles::extension) + temp_suffix);
}

/// The map's bakes under other keys (an edited map, older data): one file a
/// map. Anything but bakes is not ours to delete.
void drop_others(const fs::path& file) {
    std::error_code error;
    for (fs::directory_iterator it(file.parent_path(), error), end;
         !error && it != end; it.increment(error)) {
        if (it->path().filename() == file.filename() || !is_bake(it->path())) {
            continue;
        }
        fs::remove(it->path(), error);
        if (error) {
            break;
        }
    }
    if (error) {
        retroeng::Log::warn(log_area, name_of(file) + ": older bakes not deleted (" +
                                          error.message() + ")");
    }
}

}  // namespace

std::string IrradianceFiles::key_of(const std::string& fingerprint,
                                    const std::string& map_hash) {
    const std::string text = "data=" + fingerprint +
                             ";bake=" + std::to_string(bake_version) +
                             ";map=" + map_hash;
    return hash(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::string IrradianceFiles::map_hash_of(const baking::MapBlock& block) {
    const std::vector<std::uint8_t> bytes = block.to_bytes();
    return hash(bytes.data(), bytes.size());
}

std::string IrradianceFiles::path_of(const std::string& cache,
                                     formats::GameKind game,
                                     const std::string& key, int map) {
    return (fs::u8path(cache) / folder /
            baking::BlockStore::system_mod_name(game) / map_folder(map) /
            (key + extension))
        .u8string();
}

std::shared_ptr<const IrradianceVolume> IrradianceFiles::read(
    const std::string& file) {
    const fs::path path = fs::u8path(file);
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return nullptr;
    }

    try {
        const std::uintmax_t length = fs::file_size(path, error);
        std::ifstream stream(path, std::ios::binary);
        if (error || !stream) {
            retroeng::Log::warn(log_area, name_of(path) + ": not read; baked again");
            return nullptr;
        }
        if (!size_matches(stream, length)) {
            retroeng::Log::warn(log_area, name_of(path) +
                                              ": its size does not match its "
                                              "probes; baked again");
            return nullptr;
        }

        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char*>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size()))) {
            retroeng::Log::warn(log_area, name_of(path) + ": not read; baked again");
            return nullptr;
        }
        return std::make_shared<const IrradianceVolume>(
            IrradianceVolume::from_bytes(bytes.data(), bytes.size()));
    } catch (const std::bad_alloc&) {
        retroeng::Log::warn(log_area, name_of(path) + ": not read (out of memory); baked again");
    } catch (const std::exception& e) {
        retroeng::Log::warn(log_area, name_of(path) + ": not read (" +
                                          std::string(e.what()) + "); baked again");
    }
    return nullptr;
}

bool IrradianceFiles::write(const IrradianceVolume& volume,
                            const std::string& file) {
    const fs::path path = fs::u8path(file);
    const fs::path temp = fs::u8path(file + temp_suffix);
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    bool saved = !error;
    if (saved) {
        const std::vector<std::uint8_t> bytes = volume.to_bytes();
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        stream.close();
        saved = static_cast<bool>(stream);
    }
    if (saved) {
        fs::rename(temp, path, error);
        saved = !error;
    }
    if (!saved) {
        fs::remove(temp, error);
        retroeng::Log::warn(log_area, name_of(path) + ": not saved");
        return false;
    }

    drop_others(path);
    return true;
}

bool IrradianceFiles::remove_legacy(const std::string& user_folder) {
    const fs::path dir = fs::u8path(user_folder) / folder;
    std::error_code error;
    if (!fs::is_directory(dir, error)) {
        return false;
    }

    // Anything but bakes in it: not ours to delete.
    for (fs::recursive_directory_iterator it(dir, error), end;
         !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error) && !is_bake(it->path())) {
            retroeng::Log::info(log_area, std::string(folder) +
                                              "/ beside the game holds other "
                                              "files than bakes: kept");
            return false;
        }
    }

    if (!error) {
        fs::remove_all(dir, error);
    }
    if (error) {
        retroeng::Log::warn(log_area, std::string(folder) +
                                          "/ beside the game not deleted (" +
                                          error.message() + ")");
        return false;
    }
    retroeng::Log::info(log_area, std::string(folder) +
                                      "/ beside the game (an older build's "
                                      "bakes) deleted: the cache holds the light");
    return true;
}

}  // namespace skynet::enhanced
