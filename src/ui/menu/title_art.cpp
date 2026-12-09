#include "ui/menu/title_art.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/img_file.h"
#include "formats/palette.h"
#include "ui/menu/menu_layout.h"

namespace skynet::menu {
namespace {

constexpr int bytes_per_pixel = 4;

// The splash's text (the engine's, bottom left, white) over a darkened
// bottom: from 60 % down to 35 % bright.
constexpr float veil_top = 0.6f;
constexpr float veil_floor = 0.35f;

}  // namespace

std::optional<retroeng::platform::SplashImage> TitleArt::load(
    formats::GameData& data) {
    const auto [path, variant] = data.front_archive("MDMDIMGS.BSA");
    if (!std::filesystem::exists(std::filesystem::u8path(path))) {
        return std::nullopt;
    }

    const std::unique_ptr<formats::BsaArchive> archive =
        formats::BsaArchive::open(path, variant);
    if (!archive) {
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> col =
        archive->read(MenuLayout::title_palette);
    if (!col) {
        col = data.col_bytes(MenuLayout::title_palette);
    }

    const std::optional<std::vector<std::uint8_t>> image =
        archive->read(MenuLayout::title_image);
    if (!image || !col) {
        return std::nullopt;
    }

    const std::optional<formats::ImgFile> img = formats::ImgFile::parse(*image);
    const std::optional<formats::Palette> palette =
        formats::Palette::parse(*col);
    if (!img || !palette) {
        return std::nullopt;
    }

    retroeng::platform::SplashImage art;
    art.width = img->width();
    art.height = img->height();
    // Palette indices -> RGBA, opaque.
    art.rgba.resize(img->pixels().size() *
                    static_cast<std::size_t>(bytes_per_pixel));
    for (std::size_t i = 0; i < img->pixels().size(); ++i) {
        const int index = img->pixels()[i];
        art.rgba[i * bytes_per_pixel] = palette->r(index);
        art.rgba[i * bytes_per_pixel + 1] = palette->g(index);
        art.rgba[i * bytes_per_pixel + 2] = palette->b(index);
        art.rgba[i * bytes_per_pixel + 3] = 255;
    }
    return art;
}

std::optional<retroeng::platform::SplashImage> TitleArt::splash(
    formats::GameData& data) {
    const std::optional<retroeng::platform::SplashImage> art = load(data);
    if (!art) {
        return std::nullopt;
    }

    retroeng::platform::SplashImage splash =
        cover(*art, splash_width, splash_height);
    shade(splash, veil_top, veil_floor);
    return splash;
}

void TitleArt::shade(retroeng::platform::SplashImage& art, float top,
                     float floor) {
    if (!art.valid()) {
        return;
    }

    const int first = static_cast<int>(art.height * top);
    for (int y = first; y < art.height; ++y) {
        const float light =
            1.0f - (1.0f - floor) *
                       static_cast<float>(y - first + 1) /
                       static_cast<float>(std::max(art.height - first, 1));
        for (std::size_t i =
                 static_cast<std::size_t>(y) * art.width * bytes_per_pixel;
             i < static_cast<std::size_t>(y + 1) * art.width * bytes_per_pixel;
             i += bytes_per_pixel) {
            for (int c = 0; c < 3; ++c) {
                art.rgba[i + c] = static_cast<std::uint8_t>(
                    static_cast<float>(art.rgba[i + c]) * light);
            }
        }
    }
}

retroeng::platform::SplashImage TitleArt::cover(
    const retroeng::platform::SplashImage& art, int width, int height) {
    if (!art.valid() || width <= 0 || height <= 0) {
        return {};
    }

    const float scale =
        std::max(static_cast<float>(width) / art.width,
                 static_cast<float>(height) / art.height);
    const float x0 =
        (static_cast<float>(art.width) * scale - width) * 0.5f;
    const float y0 =
        (static_cast<float>(art.height) * scale - height) * 0.5f;
    retroeng::platform::SplashImage out;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * height *
                    bytes_per_pixel);
    for (int y = 0; y < height; ++y) {
        const int sy = std::clamp(
            static_cast<int>((static_cast<float>(y) + y0) / scale), 0,
            art.height - 1);
        for (int x = 0; x < width; ++x) {
            const int sx = std::clamp(
                static_cast<int>((static_cast<float>(x) + x0) / scale), 0,
                art.width - 1);
            const std::size_t from =
                (static_cast<std::size_t>(sy) * art.width + sx) *
                bytes_per_pixel;
            const std::size_t to =
                (static_cast<std::size_t>(y) * width + x) * bytes_per_pixel;
            for (int c = 0; c < bytes_per_pixel; ++c) {
                out.rgba[to + c] = art.rgba[from + c];
            }
        }
    }
    return out;
}

}  // namespace skynet::menu
