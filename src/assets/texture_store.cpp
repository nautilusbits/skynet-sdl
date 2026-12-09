#include "assets/texture_store.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>

#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "assets/mods/mod_content.h"
#include "assets/fire_sprites.h"

namespace skynet {

using retroeng::render::Renderer;

TextureStore::TextureStore(Renderer* renderer, const formats::GameData& data,
                           HdArt art)
    : renderer_(renderer), art_(art), data_(&data) {}

const std::optional<std::vector<std::uint8_t>>& TextureStore::bank_bytes(
    int bank) {
    auto found = bank_bytes_.find(bank);
    if (found == bank_bytes_.end()) {
        char name[16];
        std::snprintf(name, sizeof(name), "TEXTURE.%03d", bank);
        found = bank_bytes_.emplace(bank, data_->read_loose(name)).first;
    }

    return found->second;
}

const formats::TextureBank* TextureStore::bank(int bank_id) {
    auto found = banks_.find(bank_id);
    if (found == banks_.end()) {
        const auto& bytes = bank_bytes(bank_id);
        found = banks_
                    .emplace(bank_id, bytes ? formats::TextureBank::parse(*bytes)
                                            : std::nullopt)
                    .first;
    }

    return found->second ? &*found->second : nullptr;
}

const formats::TextureRecord* TextureStore::record(int bank_id, int record_id) {
    const formats::TextureBank* b = bank(bank_id);
    if (b == nullptr || b->records().empty()) {
        return nullptr;
    }

    const int index = std::clamp(record_id, 0,
                                 static_cast<int>(b->records().size()) - 1);
    const formats::TextureRecord& r =
        b->records()[static_cast<std::size_t>(index)];
    return r.is_empty() ? nullptr : &r;
}

int TextureStore::record_width(int bank_id, int record_id) {
    const formats::TextureRecord* r = record(bank_id, record_id);
    if (r == nullptr) {
        return 0;
    }

    const std::vector<formats::TextureRecord> decoded =
        r->depth > 1 ? frames(bank_id, record_id)
                     : std::vector<formats::TextureRecord>{};
    if (decoded.size() > 1) {
        int width = 0;
        for (const formats::TextureRecord& frame : decoded) {
            width = std::max(width, frame.width);
        }
        return width;
    }

    return r->width;
}

std::vector<formats::TextureRecord> TextureStore::frames(int bank_id,
                                                         int record_id) {
    const auto& bytes = bank_bytes(bank_id);
    const formats::TextureBank* b = bank(bank_id);
    if (!bytes || b == nullptr || b->records().empty()) {
        return {};
    }

    const int index = std::clamp(record_id, 0,
                                 static_cast<int>(b->records().size()) - 1);
    std::vector<formats::TextureRecord> decoded =
        formats::TextureBank::parse_record_frames(*bytes, index);
    std::vector<formats::TextureRecord> kept;
    for (formats::TextureRecord& frame : decoded) {
        if (!frame.is_empty()) {
            kept.push_back(std::move(frame));
        }
    }
    return kept;
}

std::optional<TextureStore::HdImage> TextureStore::hd_image_for(
    int bank_id, int record_id, bool opaque, int width, int height) {
    if (!hd_image) {
        return std::nullopt;
    }

    std::optional<HdImage> hd = hd_image(bank_id, record_id, opaque, width);
    if (!hd) {
        return std::nullopt;
    }

    if (hd->width < width || hd->width % width != 0 ||
        hd->height % (height * (hd->width / width)) != 0) {
        return std::nullopt;
    }

    ++hd_count_;
    return hd;
}

std::optional<GpuTexture> TextureStore::get(int bank_id, int record_id,
                                            bool opaque) {
    const Key key{bank_id, record_id, opaque};
    auto found = textures_.find(key);
    if (found != textures_.end()) {
        return found->second;
    }

    std::optional<GpuTexture> texture;
    const formats::TextureRecord* r = record(bank_id, record_id);
    if (r != nullptr) {
        std::vector<formats::TextureRecord> decoded;
        if (r->depth > 1) {
            decoded = frames(bank_id, record_id);
        }

        if (decoded.size() > 1) {
            int width = 0;
            int height = 0;
            for (const formats::TextureRecord& f : decoded) {
                width = std::max(width, f.width);
                height = std::max(height, f.height);
            }

            const std::size_t count = decoded.size();
            std::vector<std::uint8_t> pixels(
                static_cast<std::size_t>(width) * height * count, 0);
            for (std::size_t k = 0; k < count; ++k) {
                const formats::TextureRecord& f = decoded[k];
                const int ox = (width - f.width) / 2;
                const int oy = (height - f.height) / 2;
                for (int y = 0; y < f.height; ++y) {
                    std::copy_n(
                        f.pixels.begin() +
                            static_cast<std::ptrdiff_t>(y) * f.width,
                        f.width,
                        pixels.begin() +
                            static_cast<std::ptrdiff_t>(k * height + oy + y) *
                                width +
                            ox);
                }
            }

            if (opaque) {
                opaque_zero(pixels);
            }

            texture = GpuTexture{
                upload(width, height * static_cast<int>(count), pixels),
                width, height, static_cast<int>(count), r->ms_per_frame};
        } else {
            std::vector<std::uint8_t> pixels = r->pixels;
            if (opaque) {
                opaque_zero(pixels);
            }

            texture =
                GpuTexture{upload(r->width, r->height, pixels), r->width,
                           r->height};
        }

        const int stacked = texture->height * texture->frames;
        if (renderer_ != nullptr && art_ == HdArt::Mods) {
            std::optional<HdImage> hd = hd_image_for(
                bank_id, record_id, opaque, texture->width, stacked);
            if (hd &&
                hd->height * texture->width == stacked * hd->width) {
                // Relief (lit faces only) for a single frame: the colour
                // texture's next layer.
                const std::vector<std::uint8_t>* relief =
                    texture->frames == 1 && hd->relief
                        ? &*hd->relief
                        : nullptr;
                // A fire sprite meets a second palette (its flames cut out: a
                // new one each map), so it keeps its pixels; every other texture
                // is drawn through one palette at one frame count and lets them
                // go once uploaded (TextureStore.PixelsOf).
                // A sprite's index: bank << 7 | record.
                const bool keep =
                    !opaque &&
                    FireSprites::is_fire((bank_id << 7) |
                                                     record_id);
                renderer_->replace_texture(
                    texture->handle, hd->width, hd->height, hd->rgba.data(),
                    hd->rgba.size(), relief ? relief->data() : nullptr,
                    relief ? relief->size() : 0,
                    keep ? retroeng::render::HdPixels::Kept
                         : retroeng::render::HdPixels::Released);
                if (!keep) {
                    // The renderer has them: the mod's decoded copy can go with
                    // the load (ModContent.TrimHanded).
                    mods::ModContent::handed(bank_id, record_id, opaque);
                }
            }
        }

        apply_surface(bank_id, record_id, texture->handle);
        created_.push_back(TextureRef{bank_id, record_id, opaque});
    }

    textures_[key] = texture;
    return texture;
}

void TextureStore::apply_surface(int bank, int record_id,
                                 TextureHandle handle) {
    if (renderer_ == nullptr) {
        return;
    }

    renderer_->set_surface(
        handle, material_of_record ? material_of_record(bank, record_id)
                                   : Surface::matte());
}

void TextureStore::apply_bank_surface(TextureHandle handle, int bank) {
    if (renderer_ == nullptr) {
        return;
    }

    renderer_->set_surface(handle, material_of_bank
                                       ? material_of_bank(bank)
                                       : Surface::matte());
}

void TextureStore::track_bank_surface(TextureHandle handle, int bank) {
    bank_textures_[handle] = bank;
    apply_bank_surface(handle, bank);
}

void TextureStore::apply_surfaces() {
    if (renderer_ == nullptr) {
        return;
    }

    for (const auto& entry : textures_) {
        if (entry.second) {
            apply_surface(entry.first.bank, entry.first.record,
                          entry.second->handle);
        }
    }

    for (const auto& entry : bank_textures_) {
        apply_bank_surface(entry.first, entry.second);
    }
}

std::vector<int> TextureStore::banks_read() const {
    std::vector<int> banks;
    banks.reserve(bank_bytes_.size());
    for (const auto& entry : bank_bytes_) {
        banks.push_back(entry.first);
    }
    return banks;
}

const TextureRef& TextureStore::ref_of(TextureHandle handle) const {
    return created_.at(static_cast<std::size_t>(handle.index - 1));
}

void TextureStore::opaque_zero(std::uint8_t* pixels, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        if (pixels[i] == 0) {
            pixels[i] = static_cast<std::uint8_t>(formats::HazeTable::haze_index);
        }
    }
}

TextureHandle TextureStore::upload(int width, int height,
                                   const std::vector<std::uint8_t>& pixels) {
    if (renderer_ != nullptr) {
        return renderer_->create_index_texture(width, height, pixels.data(),
                                               pixels.size());
    }

    return TextureHandle{static_cast<int>(created_.size()) + 1, 1};
}

}  // namespace skynet
