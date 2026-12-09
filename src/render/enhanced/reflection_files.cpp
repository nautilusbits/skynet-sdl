// Port of SkyNet.Game/Enhanced/ReflectionFiles.cs (see the header).

#include "render/enhanced/reflection_files.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>

#include "retroeng/core/log.h"
#include "retroeng/core/sha256.h"
#include "formats/game_data.h"
#include "world/baking/block_store.h"

namespace skynet::enhanced {

namespace {

namespace fs = std::filesystem;
using retroeng::render::ReflectionProbe;
using retroeng::render::Reflections;

constexpr std::uint32_t magic = 0x50524E53;  // "SNRP"
constexpr std::size_t look_length = 16;
constexpr const char* log_area = "Render";

// The file's layout (to_bytes, ReflectionProbe::to_bytes): magic, version,
// count; each probe its length, header and 3 half floats a texel.
constexpr std::uintmax_t file_header = 3 * sizeof(std::uint32_t);
constexpr std::uintmax_t probe_header = 72;
constexpr std::uintmax_t texel_bytes = 6;

/// The longest file a capture writes: max_probes at max_size (~17 MB).
std::uintmax_t longest_file() {
    const std::uintmax_t probe =
        sizeof(std::uint32_t) + probe_header +
        texel_bytes * static_cast<std::uintmax_t>(ReflectionProbe::texel_count(
                          ReflectionProbe::max_size));
    return file_header + probe * Reflections::max_probes;
}

void put_int(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

/// A little-endian reader that throws at the end.
class Reader {
public:
    Reader(const std::uint8_t* bytes, std::size_t size) : bytes_(bytes), size_(size) {}

    std::uint32_t u32() {
        need(sizeof(std::uint32_t));
        const std::uint8_t* p = bytes_ + at_;
        at_ += sizeof(std::uint32_t);
        return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
               static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
    }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }

    const std::uint8_t* take(std::size_t count) {
        need(count);
        const std::uint8_t* p = bytes_ + at_;
        at_ += count;
        return p;
    }

private:
    void need(std::size_t count) const {
        if (size_ - at_ < count) {
            throw ReflectionFilesError("a short probe file");
        }
    }

    const std::uint8_t* bytes_;
    std::size_t size_;
    std::size_t at_ = 0;
};

}  // namespace

std::string ReflectionFiles::path_of(const std::string& cache,
                                     formats::GameKind game,
                                     const std::string& fingerprint,
                                     const std::string& look, int map) {
    char name[32];
    std::snprintf(name, sizeof(name), "MAP.%03d%s", map, extension);
    return (fs::u8path(cache) / folder / baking::BlockStore::system_mod_name(game) /
            (fingerprint + "-v" + std::to_string(capture_version)) / look / name)
        .u8string();
}

std::string ReflectionFiles::look_of(const std::vector<std::string>& mods,
                                     const std::string& detail, int ambient,
                                     const std::string& shadows) {
    std::string joined;
    for (std::size_t i = 0; i < mods.size(); ++i) {
        joined += (i == 0 ? "" : ",") + mods[i];
    }
    const std::string text = "mods=" + joined + ";detail=" + detail +
                             ";ambient=" + std::to_string(ambient) +
                             ";shadows=" + shadows;
    return retroeng::sha256_hex(text.data(), text.size()).substr(0, look_length);
}

std::optional<ReflectionFiles::Probes> ReflectionFiles::read(const std::string& file) {
    const fs::path path = fs::u8path(file);
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return std::nullopt;
    }

    // A file longer than any capture writes is never slurped.
    const std::uintmax_t length = fs::file_size(path, error);
    if (error || length > longest_file()) {
        retroeng::Log::warn(log_area, path.filename().u8string() +
                                          ": not read (too long); captured again");
        return std::nullopt;
    }

    try {
        std::ifstream stream(path, std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                              std::istreambuf_iterator<char>());
        if (!stream.eof() && stream.fail()) {
            throw ReflectionFilesError("not read");
        }
        return from_bytes(bytes.data(), bytes.size());
    } catch (const std::exception& e) {
        retroeng::Log::warn(log_area, path.filename().u8string() + ": not read (" +
                                          e.what() + "); captured again");
        return std::nullopt;
    }
}

bool ReflectionFiles::write(const std::string& file, const Probes& probes) {
    const fs::path path = fs::u8path(file);
    const fs::path temp = fs::u8path(file + ".tmp");
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    bool saved = !error;
    if (saved) {
        const std::vector<std::uint8_t> bytes = to_bytes(probes);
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
        retroeng::Log::warn(log_area, path.filename().u8string() + ": not saved");
    }
    return saved;
}

std::vector<std::uint8_t> ReflectionFiles::to_bytes(const Probes& probes) {
    std::vector<std::uint8_t> out;
    put_int(out, magic);
    put_int(out, static_cast<std::uint32_t>(capture_version));
    put_int(out, static_cast<std::uint32_t>(probes.size()));
    for (const std::shared_ptr<const ReflectionProbe>& probe : probes) {
        const std::vector<std::uint8_t> bytes = probe->to_bytes();
        put_int(out, static_cast<std::uint32_t>(bytes.size()));
        out.insert(out.end(), bytes.begin(), bytes.end());
    }
    return out;
}

ReflectionFiles::Probes ReflectionFiles::from_bytes(const std::uint8_t* bytes,
                                                    std::size_t size) {
    Reader r(bytes, size);
    if (r.u32() != magic || r.i32() != capture_version) {
        throw ReflectionFilesError("not a reflection probe file of this version");
    }

    const std::int32_t count = r.i32();
    if (count < 0 || count > Reflections::max_probes) {
        throw ReflectionFilesError(std::to_string(count) + " probes");
    }

    Probes probes;
    probes.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i) {
        const std::int32_t length = r.i32();
        if (length < 0) {
            throw ReflectionFilesError("a short probe");
        }
        const std::uint8_t* probe = r.take(static_cast<std::size_t>(length));
        try {
            probes.push_back(std::make_shared<const ReflectionProbe>(
                ReflectionProbe::from_bytes(probe, static_cast<std::size_t>(length))));
        } catch (const retroeng::render::ReflectionProbeError& e) {
            throw ReflectionFilesError(e.what());
        }
    }
    return probes;
}

}  // namespace skynet::enhanced
