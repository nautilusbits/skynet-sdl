// Port of SkyNet.Game/Menu/MenuPainter.cs.

#include "ui/menu/menu_painter.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <utility>

#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "formats/bsa.h"
#include "formats/cfa_file.h"
#include "formats/game_data.h"
#include "formats/img_file.h"
#include "formats/palette.h"
#include "gameplay/hud/hud_font.h"
#include "ui/menu/avatar_preview.h"
#include "ui/menu/tactical_preview.h"

namespace skynet::menu {

using retroeng::Vec2;
using retroeng::Vec4;
using retroeng::render::BitmapFont;
using retroeng::render::Rect;
using retroeng::render::RectF;
using retroeng::render::Renderer;
using retroeng::render::TextAlign;
using retroeng::render::TextureHandle;

namespace {

std::string lowered(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) {
        return false;
    }
    const std::string_view tail = text.substr(text.size() - suffix.size());
    return lowered(std::string(tail)) == lowered(std::string(suffix));
}

}  // namespace

MenuPainter::MenuPainter(Renderer& renderer, const formats::GameData& data)
    : renderer_(renderer), data_(data) {}

MenuPainter::~MenuPainter() { dispose(); }

MenuFrame MenuPainter::screen() const {
    return MenuFrame::for_canvas(renderer_.canvas_width(),
                                 renderer_.target().height);
}

MenuFrame MenuPainter::frame() const {
    return frame_ ? *frame_ : screen();
}

AvatarPreview& MenuPainter::avatars() {
    if (!avatars_) {
        avatars_ = std::make_unique<AvatarPreview>(renderer_, data_);
    }
    return *avatars_;
}

TacticalPreview& MenuPainter::tactical() {
    if (!tactical_) {
        tactical_ = std::make_unique<TacticalPreview>(renderer_, data_);
    }
    return *tactical_;
}

formats::BsaArchive* MenuPainter::archive() {
    if (!images_tried_) {
        images_tried_ = true;
        const auto [path, variant] = data_.front_archive("MDMDIMGS.BSA");
        if (std::filesystem::exists(std::filesystem::u8path(path))) {
            images0_ = formats::BsaArchive::open(path, variant);
        }
    }
    return images0_.get();
}

TextureHandle MenuPainter::own(TextureHandle texture) {
    owned_.push_back(texture);
    return texture;
}

std::optional<TextureHandle> MenuPainter::palette(std::string_view col) {
    const std::string key(col);
    auto found = palettes_.find(key);
    // A handle the renderer let go (a level scope released it) is made again.
    if (found == palettes_.end() ||
        (found->second && !renderer_.exists(*found->second))) {
        std::optional<std::vector<std::uint8_t>> bytes;
        if (formats::BsaArchive* bsa = archive()) {
            bytes = bsa->read(key);
        }
        if (!bytes) {
            bytes = data_.col_bytes(key);
        }
        if (!bytes) {
            bytes = data_.ui_palette_bytes();
        }

        std::optional<TextureHandle> handle;
        if (bytes) {
            if (const std::optional<formats::Palette> parsed =
                    formats::Palette::parse(*bytes)) {
                std::uint8_t rgba[formats::Palette::colors * 4];
                for (int i = 0; i < formats::Palette::colors; ++i) {
                    rgba[i * 4] = parsed->r(i);
                    rgba[i * 4 + 1] = parsed->g(i);
                    rgba[i * 4 + 2] = parsed->b(i);
                    rgba[i * 4 + 3] = 255;
                }
                handle = own(renderer_.create_palette(rgba, sizeof(rgba)));
            }
        }

        found = palettes_.insert_or_assign(key, handle).first;
    }

    return found->second;
}

std::optional<Vec4> MenuPainter::palette_colour(std::string_view col,
                                                int index) {
    const std::string key(col);
    auto found = colours_.find(key);
    if (found == colours_.end()) {
        std::optional<std::vector<std::uint8_t>> bytes;
        if (formats::BsaArchive* bsa = archive()) {
            bytes = bsa->read(key);
        }
        if (!bytes) {
            bytes = data_.col_bytes(key);
        }
        std::optional<formats::Palette> parsed;
        if (bytes) {
            parsed = formats::Palette::parse(*bytes);
        }
        found = colours_.insert_or_assign(key, std::move(parsed)).first;
    }

    if (!found->second || index < 0 || index > 255) {
        return std::nullopt;
    }

    const formats::Palette& pal = *found->second;
    return Vec4{static_cast<float>(pal.r(index)) / 255.0f,
                static_cast<float>(pal.g(index)) / 255.0f,
                static_cast<float>(pal.b(index)) / 255.0f, 1.0f};
}

std::optional<LayoutSize> MenuPainter::image_size(std::string_view name) {
    const std::optional<SizedTexture> image = load(name);
    if (!image) {
        return std::nullopt;
    }
    return LayoutSize{image->width, image->height};
}

std::optional<MenuPainter::SizedTexture> MenuPainter::load(
    std::string_view name) {
    const std::string key(name);
    auto found = images_.find(key);
    if (found == images_.end() ||
        (found->second && !renderer_.exists(found->second->handle))) {
        std::optional<SizedTexture> image;
        if (formats::BsaArchive* bsa = archive()) {
            if (const std::optional<std::vector<std::uint8_t>> bytes =
                    bsa->read(key)) {
                if (const std::optional<formats::ImgFile> img =
                        formats::ImgFile::parse(*bytes)) {
                    image = SizedTexture{
                        own(renderer_.create_index_texture(
                            img->width(), img->height(),
                            img->pixels().data(), img->pixels().size())),
                        img->width(), img->height()};
                }
            }
        }
        found = images_.insert_or_assign(key, image).first;
    }

    return found->second;
}

bool MenuPainter::image(std::string_view name, std::string_view palette_name,
                        int x, int y, float alpha) {
    const std::optional<SizedTexture> art = load(name);
    if (!art) {
        return false;
    }
    return image(name, palette_name, Rect{x, y, art->width, art->height},
                 alpha);
}

bool MenuPainter::image(std::string_view name, std::string_view palette_name,
                        const Rect& target, float alpha) {
    const std::optional<SizedTexture> art = load(name);
    if (!art) {
        return false;
    }
    const std::optional<TextureHandle> pal = palette(palette_name);
    if (!pal) {
        return false;
    }

    renderer_.draw_image(
        art->handle, *pal,
        Vec2{static_cast<float>(art->width),
             static_cast<float>(art->height)},
        RectF{0.0f, 0.0f, static_cast<float>(art->width),
              static_cast<float>(art->height)},
        frame().canvas(target), Vec4{1.0f, 1.0f, 1.0f, alpha});
    return true;
}

namespace {

// The cache key prefix of art read from the game's own data (own_image).
constexpr std::string_view own_key = "own:";

std::vector<std::uint8_t> rgba_of(const formats::Palette& palette) {
    std::vector<std::uint8_t> rgba(formats::Palette::colors * 4);
    for (int i = 0; i < formats::Palette::colors; ++i) {
        const auto at = static_cast<std::size_t>(i) * 4;
        rgba[at] = palette.r(i);
        rgba[at + 1] = palette.g(i);
        rgba[at + 2] = palette.b(i);
        rgba[at + 3] = 255;
    }
    return rgba;
}

}  // namespace

bool MenuPainter::own_image(std::string_view name,
                            std::string_view palette_name, int x, int y,
                            const std::vector<ImagePatch>& patches) {
    // Cached beside the front archive's art under their own keys.
    const std::string key = std::string(own_key) + std::string(name);
    auto found = images_.find(key);
    if (found == images_.end() ||
        (found->second && !renderer_.exists(found->second->handle))) {
        std::optional<SizedTexture> image;
        if (const auto bytes = data_.col_bytes(name)) {
            if (const auto img = formats::ImgFile::parse(*bytes)) {
                image = SizedTexture{
                    own(renderer_.create_index_texture(
                        img->width(), img->height(), img->pixels().data(),
                        img->pixels().size())),
                    img->width(), img->height()};
            }
        }
        found = images_.insert_or_assign(key, image).first;
    }

    const std::string pal_key =
        std::string(own_key) + std::string(palette_name);
    auto pal = palettes_.find(pal_key);
    if (pal == palettes_.end() ||
        (pal->second && !renderer_.exists(*pal->second))) {
        std::optional<TextureHandle> handle;
        if (const auto bytes = data_.col_bytes(palette_name)) {
            if (const auto parsed = formats::Palette::parse(*bytes)) {
                const std::vector<std::uint8_t> rgba = rgba_of(*parsed);
                handle = own(renderer_.create_palette(rgba.data(), rgba.size()));
            }
        }
        pal = palettes_.insert_or_assign(pal_key, handle).first;
    }

    if (!found->second || !pal->second) {
        return false;
    }

    const SizedTexture& art = *found->second;
    const Vec2 size{static_cast<float>(art.width),
                    static_cast<float>(art.height)};
    renderer_.draw_image(art.handle, *pal->second, size,
                         RectF{0.0f, 0.0f, size.x, size.y},
                         frame().canvas(Rect{x, y, art.width, art.height}),
                         Vec4::one());
    for (const ImagePatch& patch : patches) {
        // Index 0 is clear: black first, as under the whole image, or the
        // button shows through.
        const RectF canvas = frame().canvas(
            Rect{patch.target.x + x, patch.target.y + y, patch.target.width,
                 patch.target.height});
        renderer_.fill_rect(canvas, black);
        renderer_.draw_image(
            art.handle, *pal->second, size,
            RectF{static_cast<float>(patch.source.x),
                  static_cast<float>(patch.source.y),
                  static_cast<float>(patch.source.width),
                  static_cast<float>(patch.source.height)},
            canvas, Vec4::one());
    }
    return true;
}

void MenuPainter::picture(
    const std::vector<std::uint8_t>& pixels, const LayoutSize& size,
    const std::shared_ptr<const formats::Palette>& palette,
    const Rect& target) {
    if (!palette) {
        return;
    }

    // Made again for another size or after the renderer let them go (a
    // level scope released them).
    if (!picture_ || picture_->size.width != size.width ||
        picture_->size.height != size.height ||
        !renderer_.exists(picture_->pixels) ||
        !renderer_.exists(picture_->palette)) {
        if (picture_) {
            forget(picture_->pixels);
            forget(picture_->palette);
        }

        const std::vector<std::uint8_t> rgba = rgba_of(*palette);
        picture_ = Picture{
            own(renderer_.create_index_texture(size.width, size.height,
                                               pixels.data(), pixels.size())),
            own(renderer_.create_palette(rgba.data(), rgba.size())), pixels,
            palette, size};
    }

    Picture& pic = *picture_;
    if (pixels != pic.shown) {
        pic.shown = pixels;
        renderer_.update_texture(pic.pixels, size.width, size.height,
                                 pic.shown.data(), pic.shown.size());
    }

    if (palette != pic.colours) {
        pic.colours = palette;
        const std::vector<std::uint8_t> rgba = rgba_of(*palette);
        renderer_.update_texture(pic.palette, formats::Palette::colors, 1,
                                 rgba.data(), rgba.size());
    }

    const Vec2 extent{static_cast<float>(size.width),
                      static_cast<float>(size.height)};
    renderer_.draw_image(pic.pixels, pic.palette, extent,
                         RectF{0.0f, 0.0f, extent.x, extent.y},
                         frame().canvas(target), Vec4::one());
}

// An owned texture let go before the painter's end (one the renderer still
// has).
void MenuPainter::forget(TextureHandle texture) {
    owned_.erase(std::remove(owned_.begin(), owned_.end(), texture),
                 owned_.end());
    if (renderer_.exists(texture)) {
        renderer_.destroy(texture);
    }
}

bool MenuPainter::image_part(std::string_view name,
                             std::string_view palette_name,
                             const Rect& source, const Rect& target) {
    const std::optional<SizedTexture> image = load(name);
    if (!image) {
        return false;
    }
    const std::optional<TextureHandle> pal = palette(palette_name);
    if (!pal) {
        return false;
    }

    renderer_.draw_image(
        image->handle, *pal,
        Vec2{static_cast<float>(image->width),
             static_cast<float>(image->height)},
        RectF{static_cast<float>(source.x), static_cast<float>(source.y),
              static_cast<float>(source.width),
              static_cast<float>(source.height)},
        frame().canvas(target), Vec4::one());
    return true;
}

bool MenuPainter::image_tiled(std::string_view name,
                              std::string_view palette_name,
                              const Rect& source, const Rect& target) {
    if (!load(name) || source.width <= 0 || source.height <= 0) {
        return false;
    }

    for (int y = target.top(); y < target.bottom(); y += source.height) {
        for (int x = target.left(); x < target.right(); x += source.width) {
            const int w = std::min(source.width, target.right() - x);
            const int h = std::min(source.height, target.bottom() - y);
            image_part(name, palette_name,
                       Rect{source.x, source.y, w, h}, Rect{x, y, w, h});
        }
    }

    return true;
}

bool MenuPainter::cel(std::string_view name, int number,
                      const LayoutPoint& at, int width,
                      std::string_view palette_name) {
    const std::string key(name);
    auto found = cels_.find(key);
    if (found == cels_.end() ||
        (!found->second.empty() && !renderer_.exists(found->second[0].handle))) {
        // An .IMG (LOADBTN.IMG) is a cel of one frame.
        std::vector<SizedTexture> frames;
        if (ends_with_ignore_case(key, ".IMG")) {
            if (const std::optional<SizedTexture> img = load(key)) {
                frames.push_back(*img);
            }
        } else if (formats::BsaArchive* bsa = archive()) {
            if (const std::optional<std::vector<std::uint8_t>> bytes =
                    bsa->read(key)) {
                if (const std::optional<formats::CfaFile> cfa =
                        formats::CfaFile::parse(*bytes)) {
                    for (const std::vector<std::uint8_t>& pixels :
                         cfa->frames()) {
                        frames.push_back(SizedTexture{
                            own(renderer_.create_index_texture(
                                cfa->width(), cfa->height(), pixels.data(),
                                pixels.size())),
                            cfa->width(), cfa->height()});
                    }
                }
            }
        }
        found = cels_.insert_or_assign(key, std::move(frames)).first;
    }

    if (number < 0 || number >= static_cast<int>(found->second.size())) {
        return false;
    }
    const std::optional<TextureHandle> pal = palette(palette_name);
    if (!pal) {
        return false;
    }

    const SizedTexture& draw = found->second[static_cast<std::size_t>(number)];
    const int cut = std::clamp(width, 0, draw.width);
    if (cut > 0) {
        renderer_.draw_image(
            draw.handle, *pal,
            Vec2{static_cast<float>(draw.width),
                 static_cast<float>(draw.height)},
            RectF{0.0f, 0.0f, static_cast<float>(cut),
                  static_cast<float>(draw.height)},
            frame().canvas(static_cast<float>(at.x),
                           static_cast<float>(at.y), static_cast<float>(cut),
                           static_cast<float>(draw.height)),
            Vec4::one());
    }

    return true;
}

void MenuPainter::fill(const Rect& dos, const Vec4& colour) {
    renderer_.fill_rect(frame().canvas(dos), colour);
}

void MenuPainter::fill_window(const Vec4& colour) {
    renderer_.fill_rect(frame().window(), colour);
}

void MenuPainter::highlight(const MenuItem& item) {
    if (item.lit && cel(item.lit->art, item.lit->frame, item.lit->at)) {
        return;
    }
    highlight(item.rect);
}

void MenuPainter::highlight(const Rect& dos) {
    renderer_.fill_rect(frame().canvas(dos), highlight_colour);
}

void MenuPainter::mark(const MenuItem& item, const std::optional<LitArt>& lit) {
    if (lit && cel(lit->art, lit->frame, lit->at)) {
        return;
    }
    mark(item.rect);
}

void MenuPainter::mark(const Rect& dos) {
    renderer_.fill_rect(frame().canvas(dos), mark_colour);
}

void MenuPainter::outline(const Rect& dos, const Vec4& colour) {
    const MenuFrame used = frame();
    renderer_.frame_rect(used.canvas(dos), used.pixel(), colour);
}

std::optional<BitmapFont>& MenuPainter::font(std::string_view name) {
    const std::string key(name);
    auto found = fonts_.find(key);
    if (found == fonts_.end()) {
        found = fonts_
                    .insert_or_assign(key, hud::load_font(data_, key))
                    .first;
    }
    return found->second;
}

int MenuPainter::text(std::string_view font_name, std::string_view line,
                      float x, float y, const Vec4& colour, TextAlign align,
                      hud::TextOrigin origin) {
    std::optional<BitmapFont>& f = font(font_name);
    if (!f) {
        return 0;
    }

    // DOS text, one byte a glyph: a localized font's letters lie past 0x7F.
    const std::string utf8 = hud::font_text(line, origin);
    const MenuFrame used = frame();
    retroeng::render::text_batcher::draw(renderer_, *f, utf8,
                                         used.canvas_point(x, y),
                                         used.pixel(), colour, align);
    return f->measure(utf8);
}

void MenuPainter::text_in(std::string_view font_name, std::string line,
                          const Rect& box, const Vec4& colour,
                          hud::TextOrigin origin) {
    std::optional<BitmapFont>& f = font(font_name);
    if (!f) {
        return;
    }

    while (line.size() > 1 &&
           f->measure(hud::font_text(line, origin)) > box.width - 2) {
        line.pop_back();
    }

    text(font_name, line, static_cast<float>(box.x) +
                              static_cast<float>(box.width) / 2.0f,
         static_cast<float>(box.y) +
             std::floor(static_cast<float>(box.height - f->line_height()) /
                        2.0f),
         colour, TextAlign::centre, origin);
}

void MenuPainter::toast(std::string_view message) {
    use(std::nullopt);
    constexpr std::string_view font_name = "FONT0004.FNT";
    std::optional<BitmapFont>& f = font(font_name);
    const int w = f ? f->measure(message) : 0;
    const Rect box{(MenuFrame::screen_width - w) / 2 - 4, 184, w + 8, 11};
    fill(box, Vec4{0.0f, 0.0f, 0.0f, 0.8f});
    text_in(font_name, std::string(message), box, Vec4{1.0f, 0.85f, 0.4f, 1.0f},
            hud::TextOrigin::utf8);
}

std::optional<std::string>& MenuPainter::brief_text(std::string_view name) {
    const std::string key(name);
    auto found = texts_.find(key);
    if (found == texts_.end()) {
        std::optional<std::string> value;
        const auto [path, variant] = data_.front_archive("MDMDBRIF.BSA");
        if (std::filesystem::exists(std::filesystem::u8path(path))) {
            const std::unique_ptr<formats::BsaArchive> bsa =
                formats::BsaArchive::open(path, variant);
            if (bsa) {
                if (const std::optional<std::vector<std::uint8_t>> bytes =
                        bsa->read(key)) {
                    const auto nul =
                        std::find(bytes->begin(), bytes->end(), std::uint8_t{0});
                    value = std::string(bytes->begin(), nul);
                }
            }
        }
        found = texts_.insert_or_assign(key, std::move(value)).first;
    }
    return found->second;
}

void MenuPainter::dispose() {
    for (const TextureHandle texture : owned_) {
        renderer_.destroy(texture);
    }

    owned_.clear();
    picture_.reset();
    images_.clear();
    cels_.clear();
    palettes_.clear();
    colours_.clear();
    avatars_.reset();
    tactical_.reset();
    images0_.reset();
    images_tried_ = false;
}

}  // namespace skynet::menu
