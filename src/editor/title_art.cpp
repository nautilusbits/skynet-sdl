#include "editor/title_art.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "formats/bsa.h"
#include "formats/img_file.h"
#include "formats/palette.h"
#include "ui/menu/menu_layout.h"

namespace skynet::editor {
namespace {

constexpr int bytes_per_pixel = 4;

}  // namespace

std::optional<TitleArtImage> TitleArt::load(formats::GameData& data) {
    const auto [path, variant] = data.front_archive("MDMDIMGS.BSA");
    if (!std::filesystem::exists(path)) {
        return std::nullopt;
    }

    const std::unique_ptr<formats::BsaArchive> archive =
        formats::BsaArchive::open(path, variant);
    if (!archive) {
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> col =
        archive->read(menu::MenuLayout::title_palette);
    if (!col) {
        col = data.col_bytes(menu::MenuLayout::title_palette);
    }

    const std::optional<std::vector<std::uint8_t>> image =
        archive->read(menu::MenuLayout::title_image);
    if (!image || !col) {
        return std::nullopt;
    }

    const std::optional<formats::ImgFile> img = formats::ImgFile::parse(*image);
    const std::optional<formats::Palette> palette =
        formats::Palette::parse(*col);
    if (!img || !palette) {
        return std::nullopt;
    }

    // Palette indices ─► RGBA, opaque.
    TitleArtImage art;
    art.width = img->width();
    art.height = img->height();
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

}  // namespace skynet::editor
