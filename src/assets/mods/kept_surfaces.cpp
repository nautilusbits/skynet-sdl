// Port of SkyNet.Game/Mods/KeptSurfaces.cs: a mod's surfaces kept on the GPU
// across maps (see kept_surfaces.h).

#include "assets/mods/kept_surfaces.h"

#include <cstddef>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/render/renderer.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/replacement_surface.h"

namespace skynet::mods {

namespace {

const char* detail_name(Detail detail) {
    switch (detail) {
        case Detail::Low:
            return "LOW";
        case Detail::Medium:
            return "MED";
        default:
            return "HIGH";
    }
}

}  // namespace

KeptSurfaces::KeptSurfaces(retroeng::render::Renderer* renderer,
                           retroeng::render::TextureHandle palette)
    : renderer_(renderer),
      palette_(palette),
      detail_(ModContent::detail()),
      files_(ModContent::files()) {}

void KeptSurfaces::before_map() {
    // Owner comparison: an expired mount still differs from a new one.
    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        ModContent::files();
    const bool remounted =
        files_.owner_before(files) || files.owner_before(files_);
    if (detail_ != ModContent::detail() || remounted) {
        drop();
    }
    files_ = files;

    budget_.next();
    const std::vector<std::uint8_t> opaque(
        static_cast<std::size_t>(index_side) * index_side, 1);
    while (static_cast<int>(spare_.size()) < spares) {
        if (renderer_ != nullptr) {
            spare_.push_back(renderer_->create_index_texture(
                index_side, index_side, opaque.data(), opaque.size()));
        } else {
            spare_.push_back(
                retroeng::render::TextureHandle{++synthetic_, 1});
        }
    }
}

void KeptSurfaces::drop() {
    for (const auto& [surface, kept] : textures_) {
        (void)surface;
        if (renderer_ != nullptr) {
            renderer_->destroy(kept.first);
        }
    }

    retroeng::Log::info("Mods", "Kept surfaces: " +
                                    std::to_string(textures_.size()) +
                                    " dropped for DETAIL " +
                                    detail_name(ModContent::detail()));
    textures_.clear();
    budget_.clear();
    detail_ = ModContent::detail();
}

void KeptSurfaces::trim() {
    const std::vector<const ReplacementSurface*> freed = budget_.trim();
    for (const ReplacementSurface* surface : freed) {
        const auto found = textures_.find(surface);
        if (found == textures_.end()) {
            continue;
        }
        if (renderer_ != nullptr) {
            renderer_->destroy(found->second.first);
        }
        textures_.erase(found);
    }

    if (!textures_.empty()) {
        retroeng::Log::info(
            "Mods", "Kept surfaces: " + std::to_string(textures_.size()) +
                        ", " + std::to_string(budget_.bytes() >> 20) + " MB" +
                        (freed.empty()
                             ? std::string()
                             : " (" + std::to_string(freed.size()) +
                                   " freed)"));
    }
}

bool KeptSurfaces::holds(const ReplacementSurface& surface) const {
    return textures_.find(&surface.look()) != textures_.end();
}

std::optional<retroeng::render::TextureHandle> KeptSurfaces::texture(
    const ReplacementSurface& drawn) {
    // A copy (a frame drawn as its main model) shares the original's texture.
    const ReplacementSurface& surface = drawn.look();
    const auto found = textures_.find(&surface);
    if (found != textures_.end()) {
        budget_.touch(&surface);
        return found->second.first;
    }

    if (spare_.empty() || surface.colour.width <= 0 ||
        surface.colour.height <= 0 || surface.colour.rgba.empty()) {
        return std::nullopt;
    }

    const retroeng::render::TextureHandle handle = spare_.back();
    spare_.pop_back();
    if (renderer_ != nullptr) {
        // Released: this texture meets one palette (palette()) and one layer
        // count, so its colour texture is made once.
        renderer_->replace_texture(
            handle, surface.colour.width, surface.colour.height,
            surface.colour.rgba.data(), surface.colour.rgba.size(), nullptr, 0,
            retroeng::render::HdPixels::Released);
    }

    // A colour texture's bytes on the GPU: its layers and their mips (a third
    // more).
    const long long bytes =
        static_cast<long long>(surface.colour.rgba.size()) * 4 / 3;
    const auto inserted =
        textures_.emplace(&surface, std::make_pair(handle, bytes));
    budget_.add(&surface, bytes);
    return inserted.first->second.first;
}

}  // namespace skynet::mods
