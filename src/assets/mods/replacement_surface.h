#pragma once

// Port of SkyNet.Game/Mods/ReplacementSurface.cs: a replacement's material as
// the game draws it: an RGBA texture (premultiplied; the base colour factor
// multiplied in) or, without a texture, a 1 x 1 of the factor. With maps() the
// texture is Renderer::surface_map_layers layers of one size stacked downwards:
// base colour, normal, occlusion-roughness-metallic, emission.

#include <cstdint>
#include <optional>
#include "formats/bytes.h"
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "retroeng/platform/png_image.h"
#include "retroeng/render/material.h"
#include "assets/mods/hd_texture.h"

namespace retroeng {
struct GltfImage;
struct GltfMaterial;
struct GltfModel;
}  // namespace retroeng

namespace skynet::mods {

using retroeng::Mat4;
using retroeng::Vec4;
using retroeng::render::Material;

struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

struct ReplacementSurface {
    HdTexture colour;
    bool double_sided = false;
    retroeng::GltfAlphaMode alpha_mode = retroeng::GltfAlphaMode::Opaque;
    bool maps = false;
    /// The emission layer's scale (Material::emission).
    float emission = 1.0f;
    /// The surface this one copies (a frame or a level of detail drawn as its
    /// main model is); null: its own. Its GPU textures are made once per
    /// look().
    const ReplacementSurface* origin = nullptr;

    /// The surface whose textures this one draws with.
    const ReplacementSurface& look() const {
        return origin != nullptr ? *origin : *this;
    }

    /// How it is drawn: opaque; cut out (the alpha-tested queue: its holes cut
    /// in the depth and shadow passes too, the cutoff moved to half cover in
    /// the texels); or blended (the transparent queue, back to front, depth
    /// tested, not written, no shadow). Two-sided ones keep both faces.
    retroeng::render::RenderState state() const;

    /// A part's material with this surface's state (two-sided, cut out,
    /// blended) and maps.
    Material apply(Material material) const;

    /// This surface lit at least `floor` (0..1) of its base colour wherever the
    /// scene's light leaves it dark: the base colour times the floor added to
    /// the emission layer (linear light; divided by `emission`, which scales the
    /// layer). A surface without maps gets them: a flat normal, a rough
    /// non-metal. Floor 0: this.
    ReplacementSurface with_light_floor(float floor) const;

    /// A glTF tangent placed and packed in a vertex colour (surface maps): xyz
    /// as rgb 0-255, the bitangent's sign as alpha (255: positive; a mirroring
    /// placement turns it).
    static std::uint32_t pack_tangent(const Vec4& tangent, const Mat4& placement,
                                      bool mirrored);

    /// A glTF material's surface, its images decoded (PNG through SDL); an
    /// image that does not decode is left out with a warning.
    static ReplacementSurface build(const std::string& path,
                                    const retroeng::GltfModel& model,
                                    const retroeng::GltfMaterial& material);

    /// As above, the images given (an animated model's).
    static ReplacementSurface build(const std::string& path,
                                    const std::vector<retroeng::GltfImage>& images,
                                    const retroeng::GltfMaterial& material);

    /// The longest texture side every GPU backend takes (SDL GPU guarantees
    /// 16384 for a 2D texture); a surface's layers stack downwards, so its
    /// height is the layer's times the layers.
    static constexpr int max_texture_side = 16384;

    /// The layer size a surface is made at: w x h, scaled down (aspect kept)
    /// until the width and the stacked height (`layers` layers) fit
    /// max_texture_side; an 8192 x 8192 PBR material is made at 4096 x 4096.
    static std::pair<int, int> fit_texture(int w, int h, int layers);

    /// An embedded image decoded to straight RGBA8: PNG; none: not one.
    static std::optional<DecodedImage> decode(
        const std::vector<std::uint8_t>& data);

    /// The alpha mode's alpha: opaque left for ModContent::premultiply; a
    /// mask's cutoff moved to half cover (the enhanced shader's and the depth
    /// passes' cut, so the mips and alpha to coverage still blend about it); a
    /// blend's kept.
    static void alpha(formats::MutableByteSpan rgba,
                      retroeng::GltfAlphaMode mode, float cutoff);
};

}  // namespace skynet::mods
