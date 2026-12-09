#include "assets/mods/hires_textures.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/log.h"
#include "retroeng/core/png_writer.h"
#include "retroeng/core/mod_manifest.h"
#include "formats/palette.h"
#include "assets/mods/material_table.h"
#include "assets/mods/relief_maps.h"
#include "assets/upscale/cancelled.h"

namespace skynet::mods {
namespace {

namespace fs = std::filesystem;

/// A PNG of `pixels`; throws when the sizes do not match.
std::vector<std::uint8_t> encode(int width, int height,
                                 retroeng::PngChannels channels,
                                 formats::ByteSpan pixels) {
    std::string error;
    std::vector<std::uint8_t> png = retroeng::encode_png(
        width, height, channels, pixels.data, pixels.size,
        retroeng::DeflateLevel::Optimal, std::nullopt, &error);
    if (png.empty()) {
        throw std::invalid_argument(error);
    }

    return png;
}

std::string three_digits(int value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%03d", value);
    return text;
}

std::string bank_file_name(int bank) {
    return "TEXTURE." + three_digits(bank);
}

std::string lower_extension(const std::string& path) {
    std::string extension = retroeng::path_extension(path);
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    return extension;
}

std::vector<std::uint8_t> read_all(const std::string& path) {
    const std::shared_ptr<retroeng::FileHandle> file =
        retroeng::FileHandle::open_read(path);
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(file->size()));
    std::size_t done = 0;
    while (done < bytes.size()) {
        const std::size_t got =
            file->read_at(static_cast<std::int64_t>(done),
                          bytes.data() + done, bytes.size() - done);
        if (got == 0) {
            break;
        }
        done += got;
    }
    bytes.resize(done);
    return bytes;
}

/// A rounded number as C#'s Math.Round(x, 2).ToString(): no trailing zeros.
std::string round2(double value) {
    const double rounded = std::round(value * 100.0) / 100.0;
    std::string text = std::to_string(rounded);
    if (text.find('.') != std::string::npos) {
        while (!text.empty() && text.back() == '0') {
            text.pop_back();
        }
        if (!text.empty() && text.back() == '.') {
            text.pop_back();
        }
    }
    return text.empty() ? "0" : text;
}

std::string whole_seconds(double seconds) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", seconds);
    return text;
}

double seconds_between(std::chrono::steady_clock::time_point start,
                       std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double>(end - start).count();
}

}  // namespace

std::vector<formats::TextureStackRecord> HiresTextures::records(
    const formats::GameData& data, const std::set<int>* banks) {
    std::vector<formats::TextureStackRecord> all;
    for (int bank = 0; bank <= formats::TextureStack::max_bank; ++bank) {
        if (banks != nullptr && banks->count(bank) == 0) {
            continue;
        }
        const std::optional<std::vector<std::uint8_t>> bytes =
            data.read_loose(bank_file_name(bank));
        if (!bytes) {
            continue;
        }

        std::vector<formats::TextureStackRecord> found =
            formats::TextureStack::records(bank, formats::ByteSpan(*bytes));
        all.insert(all.end(), std::make_move_iterator(found.begin()),
                   std::make_move_iterator(found.end()));
    }
    return all;
}

int HiresTextures::upscale(const std::vector<formats::TextureStackRecord>& records,
                           formats::ByteSpan palette_rgb,
                           retroeng::platform::ImageUpscaler& upscaler,
                           const Sink& sink,
                           const Progress& progress,
                           const std::atomic<bool>* cancel) {
    if (palette_rgb.size < formats::Palette::raw_size) {
        throw std::invalid_argument("the palette is short");
    }

    const std::size_t count = records.size();
    std::vector<std::size_t> first(count + 1, 0);
    for (std::size_t r = 0; r < count; ++r) {
        first[r + 1] = first[r] +
                       static_cast<std::size_t>(records[r].frames);
    }

    std::vector<upscale::RgbImage> frames(first.back());
    const int total = static_cast<int>(count);
    std::atomic<int> prepared{0};
    retroeng::JobSystem::shared().parallel_for(total, 1, [&](int r) {
        upscale::throw_if_cancelled(cancel);
        const formats::TextureStackRecord& record =
            records[static_cast<std::size_t>(r)];
        const std::size_t n = static_cast<std::size_t>(record.width) *
                              static_cast<std::size_t>(record.height);
        if (record.frames < 1 ||
            record.pixels.size() < n * static_cast<std::size_t>(record.frames)) {
            throw std::invalid_argument("TEXTURE." +
                                        three_digits(record.bank) + "/" +
                                        three_digits(record.index) +
                                        " is short");
        }

        for (int k = 0; k < record.frames; ++k) {
            const std::uint8_t* index =
                record.pixels.data() + static_cast<std::size_t>(k) * n;
            std::vector<float> rgb(n * 3);
            std::vector<bool> mask(n);
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint8_t value = index[i];
                mask[i] = value != 0;
                const std::size_t colour =
                    static_cast<std::size_t>(value) * 3;
                rgb[i * 3] = palette_rgb[colour];
                rgb[i * 3 + 1] = palette_rgb[colour + 1];
                rgb[i * 3 + 2] = palette_rgb[colour + 2];
            }

            if (record.holes()) {
                upscale::TexturePipeline::fill_holes(
                    rgb, mask, record.width, record.height, !record.sprite);
            }
            frames[first[static_cast<std::size_t>(r)] +
                   static_cast<std::size_t>(k)] =
                upscale::TexturePipeline::padded(rgb, record.width,
                                                 record.height, !record.sprite);
        }

        const int done = ++prepared;
        if (progress) {
            progress("PREPARING", done, total);
        }
    });

    const int factor = upscaler.factor();
    const std::array<std::uint8_t, 3> hole = {
        palette_rgb[static_cast<std::size_t>(haze_index) * 3],
        palette_rgb[static_cast<std::size_t>(haze_index) * 3 + 1],
        palette_rgb[static_cast<std::size_t>(haze_index) * 3 + 2]};
    retroeng::platform::ToolOutcome outcome;
    const std::unique_ptr<retroeng::platform::UpscaledBatch> scaled =
        upscaler.upscale(
            frames,
            [&progress, &frames](int done) {
                if (progress) {
                    progress("UPSCALING", done,
                             static_cast<int>(frames.size()));
                }
            },
            cancel, &outcome);
    if (outcome.error == retroeng::platform::ToolError::Cancelled) {
        throw upscale::Cancelled();
    }
    if (scaled == nullptr) {
        throw UpscaleFailed(outcome);
    }

    std::atomic<int> written{0};
    retroeng::JobSystem::shared().parallel_for(total, 1, [&](int r) {
        upscale::throw_if_cancelled(cancel);
        const formats::TextureStackRecord& record =
            records[static_cast<std::size_t>(r)];
        const std::size_t n = static_cast<std::size_t>(record.width) *
                              static_cast<std::size_t>(record.height);
        const std::size_t frame_bytes =
            n * static_cast<std::size_t>(factor) *
            static_cast<std::size_t>(factor) * 4;
        std::vector<std::uint8_t> rgba(
            frame_bytes * static_cast<std::size_t>(record.frames));
        std::vector<bool> mask(n);
        for (int k = 0; k < record.frames; ++k) {
            const std::uint8_t* index =
                record.pixels.data() + static_cast<std::size_t>(k) * n;
            for (std::size_t i = 0; i < n; ++i) {
                mask[i] = index[i] != 0;
            }

            const int at = static_cast<int>(
                first[static_cast<std::size_t>(r)] +
                static_cast<std::size_t>(k));
            const std::optional<upscale::RgbImage> image = scaled->image(at);
            if (!image) {
                throw UpscaleFailed({retroeng::platform::ToolError::Failed,
                                     "result " + std::to_string(at) +
                                         " does not read"});
            }

            upscale::TexturePipeline::finish(
                *image, factor, mask, record.width, record.height, hole,
                formats::MutableByteSpan(
                    rgba.data() +
                        static_cast<std::size_t>(k) * frame_bytes,
                    frame_bytes));
        }

        sink(record, rgba);
        const int done = ++written;
        if (progress) {
            progress("WRITING", done, total);
        }
    });

    return static_cast<int>(frames.size());
}

void HiresTextures::generate(const formats::GameData& data,
                             const std::string& mods_dir,
                             const std::string& work_dir,
                             retroeng::platform::ImageUpscaler& upscaler,
                             const std::set<int>* banks,
                             const Progress& progress,
                             const std::atomic<bool>* cancel) {
    const auto clock = std::chrono::steady_clock::now();
    const std::optional<std::vector<std::uint8_t>> palette_bytes =
        data.palette_bytes();
    const std::optional<formats::Palette> palette =
        palette_bytes ? formats::Palette::parse(formats::ByteSpan(*palette_bytes))
                      : std::nullopt;
    if (!palette) {
        throw std::invalid_argument("no game palette");
    }

    const std::vector<formats::TextureStackRecord> all = records(data, banks);
    if (all.empty()) {
        throw std::invalid_argument("no TEXTURE records");
    }

    const std::string staging = retroeng::path_join(work_dir, "mod");
    {
        std::error_code error;
        if (fs::is_directory(fs::u8path(staging), error)) {
            fs::remove_all(fs::u8path(staging), error);
        }
    }

    std::atomic<std::int64_t> bytes{0};
    std::atomic<std::int64_t> upscale_start_us{0};
    std::atomic<std::int64_t> upscale_end_us{0};
    const auto now_us = [&clock] {
        return std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now() - clock)
            .count();
    };

    const int frames = upscale(
        all, formats::ByteSpan(palette->rgb()), upscaler,
        [&](const formats::TextureStackRecord& record,
            const std::vector<std::uint8_t>& rgba) {
            const int factor = upscaler.factor();
            const std::vector<std::uint8_t> png = encode(
                record.width * factor,
                record.height * factor * record.frames,
                retroeng::PngChannels::Rgba, rgba);
            const std::string path = retroeng::path_join(
                staging, relative_path(record.bank, record.index));
            retroeng::FileWriter file(path);
            if (!png.empty()) {
                file.write(png.data(), png.size());
            }
            file.close();
            bytes += static_cast<std::int64_t>(png.size());
            if (!record.sprite) {
                bytes += write_relief(path, record.width * factor,
                                      record.height * factor * record.frames,
                                      record.frames, factor, rgba);
            }
        },
        [&](std::string_view phase, int done, int total) {
            if (phase == "UPSCALING") {
                if (upscale_start_us.load() == 0) {
                    upscale_start_us.store(now_us());
                }
            } else if (phase == "WRITING") {
                if (upscale_end_us.load() == 0) {
                    upscale_end_us.store(now_us());
                }
            }
            if (progress) {
                progress(phase, done, total);
            }
        },
        cancel);

    upscale::throw_if_cancelled(cancel);
    const std::string mod = retroeng::path_join(mods_dir, mod_name);
    for (const std::string& file : retroeng::list_files_recursive(staging)) {
        if (lower_extension(file) != ".png") {
            continue;
        }
        const std::string target = retroeng::path_join(
            mod, retroeng::relative_path(staging, file));
        if (!retroeng::create_directories(retroeng::path_parent(target))) {
            throw retroeng::IoError("cannot make " +
                                    retroeng::path_parent(target));
        }
        if (!retroeng::move_file_overwrite(file, target)) {
            throw retroeng::IoError("cannot move " + file + " to " + target);
        }
    }

    {
        std::error_code error;
        fs::remove_all(fs::u8path(staging), error);
        if (retroeng::list_files(work_dir).empty() &&
            retroeng::list_directories(work_dir).empty()) {
            fs::remove(fs::u8path(work_dir), error);
        }
    }

    retroeng::write_text_file(
        retroeng::path_join(mod, retroeng::ModManifest::file_name),
        "{\n \"name\": \"Hi-res textures (Real-ESRGAN x4plus)\",\n"
        " \"version\": \"1\",\n"
        " \"description\": \"The game's own textures upscaled 4x by "
        "Real-ESRGAN x4plus (BSD-3-Clause), made by GENERATE HI-RES "
        "TEXTURES.\"\n}\n");

    const std::int64_t start_us = upscale_start_us.load();
    const std::int64_t end_us = upscale_end_us.load();
    const double upscale_seconds =
        start_us > 0 && end_us >= start_us
            ? static_cast<double>(end_us - start_us) / 1000000.0
            : 0.0;
    const double total_seconds = seconds_between(clock,
                                                 std::chrono::steady_clock::now());
    const std::string stats =
        "{\n \"method\": \"" + std::string(method) + "\",\n" +
        " \"licence\": \"" + std::string(licence) + "\",\n" +
        " \"records\": " + std::to_string(all.size()) + ",\n" +
        " \"frames\": " + std::to_string(frames) + ",\n" +
        " \"model_load_s\": 0.0,\n" +
        " \"upscale_s\": " + round2(upscale_seconds) + ",\n" +
        " \"total_s\": " + round2(total_seconds) + ",\n" +
        " \"bytes\": " + std::to_string(bytes.load()) + "\n}";
    retroeng::write_text_file(retroeng::path_join(mod, "upscale-stats.json"),
                              stats);

    retroeng::Log::info(
        "Textures", std::string(mod_name) + ": " +
                        std::to_string(all.size()) + " records, " +
                        std::to_string(frames) + " frames, " +
                        std::to_string(bytes.load() / (1 << 20)) + " MB in " +
                        whole_seconds(total_seconds) + " s");
}

std::int64_t HiresTextures::write_relief(const std::string& path, int width,
                                         int height, int frames, int factor,
                                         formats::ByteSpan rgba) {
    const auto maps = ReliefMaps::make(rgba, width, height, frames, factor,
                                       /*wrap=*/true);
    const std::string stem = retroeng::path_join(
        retroeng::path_parent(path), retroeng::path_stem(path));
    const std::vector<std::uint8_t> normal =
        encode(width, height, retroeng::PngChannels::Rgb, maps.first);
    const std::vector<std::uint8_t> roughness =
        encode(width, height, retroeng::PngChannels::Grey, maps.second);
    retroeng::FileWriter normal_file(stem + normal_suffix + ".png");
    if (!normal.empty()) {
        normal_file.write(normal.data(), normal.size());
    }
    normal_file.close();
    retroeng::FileWriter roughness_file(stem + roughness_suffix + ".png");
    if (!roughness.empty()) {
        roughness_file.write(roughness.data(), roughness.size());
    }
    roughness_file.close();
    return static_cast<std::int64_t>(normal.size() + roughness.size());
}

int HiresTextures::generate_relief(
    const formats::GameData& data, const std::string& mod_dir,
    const std::function<std::optional<retroeng::platform::RgbaImage>(
        const std::vector<std::uint8_t>&)>& decode) {
    const auto clock = std::chrono::steady_clock::now();
    std::vector<formats::TextureStackRecord> faces;
    for (formats::TextureStackRecord& record : records(data)) {
        if (!record.sprite) {
            faces.push_back(std::move(record));
        }
    }

    std::atomic<int> done{0};
    const int total = static_cast<int>(faces.size());
    retroeng::JobSystem::shared().parallel_for(total, 1, [&](int i) {
        const formats::TextureStackRecord& record =
            faces[static_cast<std::size_t>(i)];
        const std::string path = retroeng::path_join(
            mod_dir, relative_path(record.bank, record.index));
        if (!retroeng::file_exists(path)) {
            return;
        }

        const std::optional<retroeng::platform::RgbaImage> image =
            decode(read_all(path));
        if (!image) {
            return;
        }

        const int factor = record.width > 0 ? image->width / record.width : 0;
        if (factor < 1 || image->width != record.width * factor ||
            image->height != record.height * factor * record.frames) {
            char line[192];
            std::snprintf(line, sizeof(line),
                          "%s: %d x %d does not scale the record's %d x %d x "
                          "%d",
                          path.c_str(), image->width, image->height,
                          record.width, record.height, record.frames);
            retroeng::Log::warn("Textures", line);
            return;
        }

        write_relief(path, image->width, image->height, record.frames, factor,
                     image->rgba);
        ++done;
    });

    std::string line = mod_dir + ": relief maps for " +
                       std::to_string(done.load()) + " of " +
                       std::to_string(faces.size()) + " records in " +
                       whole_seconds(seconds_between(
                           clock, std::chrono::steady_clock::now())) +
                       " s";
    retroeng::Log::info("Textures", line);
    return done.load();
}

std::string HiresTextures::relative_path(int bank, int record) {
    return "textures/TEXTURE." + three_digits(bank) + "/" +
           three_digits(record) + ".png";
}

}  // namespace skynet::mods
