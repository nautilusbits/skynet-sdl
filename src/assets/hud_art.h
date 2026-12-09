#pragma once

// Port of SkyNet.Game/Hud/HudArt.cs: the HUD's art for one HudArtSet, .IMG and
// .CFA images read from MDMDHRES.BSA first in the hi-res set (as SKYNET.EXE /g
// does through its MDMDHRES handle), MDMDIMGS.BSA otherwise and for anything
// the hi-res archive lacks, made into index textures once each, plus the game
// palette and a one-colour mask palette (index 1 white) for tinted masks.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "formats/bsa.h"
#include "formats/cfa_file.h"
#include "formats/img_file.h"
#include "formats/palette.h"
#include "core/hud_art_set.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet {

using retroeng::render::TextureHandle;

/// An image on the GPU (index texture) with its pixels kept for the CPU side
/// (reticle shape).
struct HudImage {
    TextureHandle handle;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    bool from_hires = false;

    retroeng::Vec2 size() const {
        return retroeng::Vec2{static_cast<float>(width),
                              static_cast<float>(height)};
    }
};

/// A .CFA's frame count and frame size, without its textures.
struct CelShape {
    int frames = 0;
    int width = 0;
    int height = 0;
    bool from_hires = false;
};

class HudArt {
public:
    HudArt(retroeng::render::Renderer& renderer,
           const formats::GameData& data, HudArtSet set = HudArtSet::LowRes);
    ~HudArt();

    HudArt(const HudArt&) = delete;
    HudArt& operator=(const HudArt&) = delete;

    HudArtSet set() const { return set_; }
    TextureHandle palette() const { return palette_; }
    TextureHandle mask_palette() const { return mask_palette_; }

    /// A palette index's colour (opaque) as a tint.
    retroeng::Vec4 colour(int index) const;

    /// An .IMG of the set; null when neither archive has it.
    const HudImage* image(std::string_view name);

    /// An .IMG as a mask: every non-zero pixel index 1 (drawn with
    /// mask_palette(), tinted).
    const HudImage* mask(std::string_view name);

    /// A .CFA's frames (either layout); empty when absent.
    const std::vector<HudImage>& cel(std::string_view name);

    /// A .CFA's shape as cel() would make it, read without textures or the
    /// cache (any thread while the art is not replaced); nullopt when absent.
    std::optional<CelShape> cel_shape(std::string_view name) const;

    /// An .IMG of the 640 x 480 set (MDMDHRES.BSA) whatever the set in use,
    /// its pixels only (no texture: the vehicle reticle's shape); nullopt when
    /// the archive or the image is missing.
    std::optional<formats::ImgFile> hires_image(std::string_view name) const;

    /// The weapon icon of DOS record `record` (WEAPONnn.IMG).
    const HudImage* weapon_icon(int record);

private:
    using ReadResult = std::pair<std::vector<std::uint8_t>, bool>;

    std::optional<ReadResult> read(std::string_view name) const;
    static std::optional<std::vector<std::uint8_t>> read_from(
        const std::pair<std::string, formats::BsaVariant>& archive,
        std::string_view name);
    HudImage make(int width, int height, std::vector<std::uint8_t> pixels,
                  bool hires);
    TextureHandle own(TextureHandle texture);

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    HudArtSet set_;
    formats::Palette palette_rgb_;
    TextureHandle palette_;
    TextureHandle mask_palette_;
    std::map<std::string, std::optional<HudImage>> images_;
    std::map<std::string, std::optional<HudImage>> masks_;
    std::map<std::string, std::vector<HudImage>> cels_;
    std::vector<HudImage> no_cels_;
    std::vector<TextureHandle> owned_;
};

}  // namespace skynet
