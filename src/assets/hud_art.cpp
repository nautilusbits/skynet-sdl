#include "assets/hud_art.h"

#include <array>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "retroeng/core/file_io.h"
#include "retroeng/render/renderer.h"
#include "formats/bsa.h"
#include "formats/cfa_file.h"
#include "formats/game_data.h"
#include "formats/img_file.h"

namespace skynet {
namespace {

formats::Palette palette_of(const formats::GameData& data) {
    const auto bytes = data.palette_bytes();
    const auto parsed =
        bytes ? formats::Palette::parse(
                    formats::ByteSpan{bytes->data(), bytes->size()})
              : std::nullopt;
    if (!bytes || !parsed) {
        throw std::runtime_error(
            "No game palette (SKYNET.COL) in the data folder.");
    }

    return *parsed;
}

}  // namespace

HudArt::HudArt(retroeng::render::Renderer& renderer,
               const formats::GameData& data, HudArtSet set)
    : renderer_(renderer),
      data_(data),
      set_(set),
      palette_rgb_(palette_of(data)) {
    std::array<std::uint8_t, 256 * 4> rgba{};
    for (int i = 0; i < 256; ++i) {
        rgba[static_cast<std::size_t>(i) * 4] = palette_rgb_.r(i);
        rgba[static_cast<std::size_t>(i) * 4 + 1] = palette_rgb_.g(i);
        rgba[static_cast<std::size_t>(i) * 4 + 2] = palette_rgb_.b(i);
        rgba[static_cast<std::size_t>(i) * 4 + 3] = 255;
    }
    palette_ = own(renderer_.create_palette(rgba.data(), rgba.size()));

    std::array<std::uint8_t, 256 * 4> mask{};
    mask[4] = mask[5] = mask[6] = mask[7] = 255;
    mask_palette_ = own(renderer_.create_palette(mask.data(), mask.size()));
}

HudArt::~HudArt() {
    for (const TextureHandle texture : owned_) {
        renderer_.destroy(texture);
    }
}

retroeng::Vec4 HudArt::colour(int index) const {
    const int i = index & 0xFF;
    return retroeng::Vec4{static_cast<float>(palette_rgb_.r(i)) / 255.0f,
                          static_cast<float>(palette_rgb_.g(i)) / 255.0f,
                          static_cast<float>(palette_rgb_.b(i)) / 255.0f,
                          1.0f};
}

const HudImage* HudArt::image(std::string_view name) {
    const std::string key(name);
    auto it = images_.find(key);
    // A handle a renderer scope let go (made while a level's scope was open)
    // is made again.
    if (it == images_.end() ||
        (it->second && !renderer_.exists(it->second->handle))) {
        std::optional<HudImage> image;
        if (const auto src = read(key)) {
            if (const auto img = formats::ImgFile::parse(formats::ByteSpan{
                    src->first.data(), src->first.size()})) {
                image = make(img->width(), img->height(), img->pixels(),
                             src->second);
            }
        }
        it = images_.insert_or_assign(key, std::move(image)).first;
    }

    return it->second ? &*it->second : nullptr;
}

const HudImage* HudArt::mask(std::string_view name) {
    const std::string key(name);
    auto it = masks_.find(key);
    if (it == masks_.end() ||
        (it->second && !renderer_.exists(it->second->handle))) {
        std::optional<HudImage> mask;
        if (const HudImage* img = image(key)) {
            std::vector<std::uint8_t> pixels(img->pixels.size());
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                pixels[i] = img->pixels[i] != 0 ? 1 : 0;
            }
            mask = make(img->width, img->height, std::move(pixels),
                        img->from_hires);
        }
        it = masks_.insert_or_assign(key, std::move(mask)).first;
    }

    return it->second ? &*it->second : nullptr;
}

const std::vector<HudImage>& HudArt::cel(std::string_view name) {
    auto it = cels_.find(std::string(name));
    if (it == cels_.end() ||
        (!it->second.empty() &&
         !renderer_.exists(it->second.front().handle))) {
        std::vector<HudImage> frames;
        if (const auto src = read(name)) {
            if (const auto cfa = formats::CfaFile::parse(formats::ByteSpan{
                    src->first.data(), src->first.size()})) {
                const int count = static_cast<int>(cfa->frames().size());
                frames.reserve(static_cast<std::size_t>(count));
                for (int f = 0; f < count; ++f) {
                    frames.push_back(make(cfa->width(), cfa->height(),
                                          cfa->frames()[static_cast<std::size_t>(f)],
                                          src->second));
                }
            }
        }
        it = cels_.insert_or_assign(std::string(name), std::move(frames)).first;
    }

    return it->second;
}

std::optional<CelShape> HudArt::cel_shape(std::string_view name) const {
    const auto src = read(name);
    if (!src) {
        return std::nullopt;
    }
    const auto cfa = formats::CfaFile::parse(
        formats::ByteSpan{src->first.data(), src->first.size()});
    if (!cfa) {
        return std::nullopt;
    }
    return CelShape{static_cast<int>(cfa->frames().size()), cfa->width(),
                    cfa->height(), src->second};
}

std::optional<formats::ImgFile> HudArt::hires_image(
    std::string_view name) const {
    const auto bytes = read_from(data_.hires_archive(), name);
    if (!bytes) {
        return std::nullopt;
    }
    return formats::ImgFile::parse(
        formats::ByteSpan{bytes->data(), bytes->size()});
}

const HudImage* HudArt::weapon_icon(int record) {
    if (record < 0) {
        return nullptr;
    }

    char name[16];
    std::snprintf(name, sizeof(name), "WEAPON%02d.IMG", record);
    return image(name);
}

std::optional<HudArt::ReadResult> HudArt::read(std::string_view name) const {
    if (set_ == HudArtSet::HiRes) {
        if (auto hi = read_from(data_.hires_archive(), name)) {
            return ReadResult{std::move(*hi), true};
        }
    }

    if (auto lo = read_from(data_.front_archive("MDMDIMGS.BSA"), name)) {
        return ReadResult{std::move(*lo), false};
    }

    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> HudArt::read_from(
    const std::pair<std::string, formats::BsaVariant>& archive,
    std::string_view name) {
    if (!retroeng::file_exists(archive.first)) {
        return std::nullopt;
    }

    const auto bsa = formats::BsaArchive::open(archive.first, archive.second);
    return bsa->read(name);
}

HudImage HudArt::make(int width, int height,
                      std::vector<std::uint8_t> pixels, bool hires) {
    HudImage image;
    image.handle = own(renderer_.create_index_texture(
        width, height, pixels.data(), pixels.size()));
    image.width = width;
    image.height = height;
    image.pixels = std::move(pixels);
    image.from_hires = hires;
    return image;
}

TextureHandle HudArt::own(TextureHandle texture) {
    owned_.push_back(texture);
    return texture;
}

}  // namespace skynet
