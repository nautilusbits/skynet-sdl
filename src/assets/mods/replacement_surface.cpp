#include "assets/mods/replacement_surface.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/log.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/srgb.h"
#include "assets/mods/hd_detail.h"
#include "assets/mods/mod_content.h"

namespace skynet::mods {

namespace {

using retroeng::GltfAlphaMode;
using retroeng::GltfImage;
using retroeng::GltfMaterial;
using retroeng::render::Cull;
using retroeng::render::Depth;
using retroeng::render::Blend;
using retroeng::render::RenderState;
using retroeng::render::srgb::from_linear;
using retroeng::render::srgb::to_linear_table;

std::uint8_t to_srgb(float linear) {
    // Linear 0-1 to sRGB bytes in 4096 steps (a texture's worth of pow calls
    // is slow).
    static const std::vector<std::uint8_t> table = [] {
        std::vector<std::uint8_t> values(4096);
        for (int i = 0; i < 4096; ++i) {
            values[static_cast<std::size_t>(i)] =
                from_linear(static_cast<float>(i) / 4095.0f);
        }
        return values;
    }();
    const int at = std::clamp(static_cast<int>(linear * 4095.0f + 0.5f), 0, 4095);
    return table[static_cast<std::size_t>(at)];
}

void fill(formats::MutableByteSpan rgba, std::uint8_t r, std::uint8_t g,
          std::uint8_t b, std::uint8_t a) {
    for (std::size_t i = 0; i + 3 < rgba.size; i += 4) {
        rgba[i] = r;
        rgba[i + 1] = g;
        rgba[i + 2] = b;
        rgba[i + 3] = a;
    }
}

/// A layer of unsigned values (0-1), stored so the sRGB texture's decode gives
/// them back.
void store(formats::MutableByteSpan target, std::size_t at, float r, float g,
           float b) {
    target[at] = to_srgb(r);
    target[at + 1] = to_srgb(g);
    target[at + 2] = to_srgb(b);
    target[at + 3] = 255;
}

/// An image at `w` x `h` (bilinear, wrapping as the texture repeats), into
/// `target`.
void resize(const DecodedImage& image, int w, int h,
            formats::MutableByteSpan target) {
    const std::size_t size = static_cast<std::size_t>(w) * h * 4;
    if (image.width == w && image.height == h) {
        std::copy_n(image.rgba.data(),
                    std::min(size, image.rgba.size()), target.data);
        return;
    }

    for (int y = 0; y < h; ++y) {
        const float sy = (static_cast<float>(y) + 0.5f) *
                             static_cast<float>(image.height) /
                             static_cast<float>(h) -
                         0.5f;
        const int y0 = static_cast<int>(std::floor(sy));
        const float fy = sy - static_cast<float>(y0);
        const int r0 = ((y0 % image.height) + image.height) % image.height;
        const int r1 = (((y0 + 1) % image.height) + image.height) % image.height;
        for (int x = 0; x < w; ++x) {
            const float sx = (static_cast<float>(x) + 0.5f) *
                                 static_cast<float>(image.width) /
                                 static_cast<float>(w) -
                             0.5f;
            const int x0 = static_cast<int>(std::floor(sx));
            const float fx = sx - static_cast<float>(x0);
            const int c0 = ((x0 % image.width) + image.width) % image.width;
            const int c1 = (((x0 + 1) % image.width) + image.width) % image.width;
            for (int ch = 0; ch < 4; ++ch) {
                const auto at = [&](int row, int col) {
                    return static_cast<float>(
                        image.rgba[(static_cast<std::size_t>(row) *
                                        image.width +
                                    col) *
                                       4 +
                                   ch]);
                };
                const float top = at(r0, c0) + (at(r0, c1) - at(r0, c0)) * fx;
                const float bottom = at(r1, c0) + (at(r1, c1) - at(r1, c0)) * fx;
                target[(static_cast<std::size_t>(y) * w + x) * 4 + ch] =
                    static_cast<std::uint8_t>(std::clamp(
                        static_cast<int>(top + (bottom - top) * fy + 0.5f), 0,
                        255));
            }
        }
    }
}

/// The normal map (its scale applied: x and y scaled, made unit again); flat
/// without one.
void normal_layer(const std::optional<DecodedImage>& map, float scale, int w,
                  int h, formats::MutableByteSpan target) {
    if (!map) {
        store(target, 0, 0.5f, 0.5f, 1.0f);
        fill(target, target[0], target[1], target[2], 255);
        return;
    }

    resize(*map, w, h, target);
    for (std::size_t i = 0; i + 3 < target.size; i += 4) {
        retroeng::Vec3 n{
            static_cast<float>(target[i]) / 127.5f - 1.0f,
            static_cast<float>(target[i + 1]) / 127.5f - 1.0f,
            static_cast<float>(target[i + 2]) / 127.5f - 1.0f};
        n = retroeng::Vec3{n.x * scale, n.y * scale, n.z};
        n = n.length_squared() > 1e-12f ? n.normalized()
                                        : retroeng::Vec3{0.0f, 0.0f, 1.0f};
        store(target, i, n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f,
              n.z * 0.5f + 0.5f);
    }
}

/// Occlusion (red of its map, by its strength), roughness and metallic (green
/// and blue of theirs, by their factors).
void orm_layer(const std::optional<DecodedImage>& occlusion, float strength,
               const std::optional<DecodedImage>& metallic_roughness,
               float roughness, float metallic, int w, int h,
               formats::MutableByteSpan target) {
    const std::size_t size = static_cast<std::size_t>(w) * h * 4;
    if (!occlusion && !metallic_roughness) {
        store(target, 0, 1.0f, roughness, metallic);
        fill(target, target[0], target[1], target[2], 255);
        return;
    }

    std::vector<std::uint8_t> occ;
    std::vector<std::uint8_t> mr;
    if (occlusion) {
        occ.assign(size, 0);
        resize(*occlusion, w, h, occ);
    }
    if (metallic_roughness) {
        mr.assign(size, 0);
        resize(*metallic_roughness, w, h, mr);
    }

    for (std::size_t i = 0; i + 3 < size; i += 4) {
        const float ao =
            !occ.empty() ? 1.0f + strength * (occ[i] / 255.0f - 1.0f) : 1.0f;
        const float rough =
            roughness * (!mr.empty() ? mr[i + 1] / 255.0f : 1.0f);
        const float metal =
            metallic * (!mr.empty() ? mr[i + 2] / 255.0f : 1.0f);
        store(target, i, ao, rough, metal);
    }
}

/// The emission: its map (sRGB) times its factor (linear), sRGB again; black
/// without.
void emissive_layer(const std::optional<DecodedImage>& map,
                    const retroeng::Vec3& factor, int w, int h,
                    formats::MutableByteSpan target) {
    if (!map) {
        fill(target, to_srgb(factor.x), to_srgb(factor.y), to_srgb(factor.z),
             255);
        return;
    }

    resize(*map, w, h, target);
    for (std::size_t i = 0; i + 3 < target.size; i += 4) {
        target[i] = to_srgb(to_linear_table()[target[i]] * factor.x);
        target[i + 1] = to_srgb(to_linear_table()[target[i + 1]] * factor.y);
        target[i + 2] = to_srgb(to_linear_table()[target[i + 2]] * factor.z);
        target[i + 3] = 255;
    }
}

}  // namespace

RenderState ReplacementSurface::state() const {
    const Cull cull = double_sided ? Cull::None : Cull::Back;
    switch (alpha_mode) {
        case GltfAlphaMode::Mask:
            return RenderState{retroeng::render::queues::alpha_test, cull};
        case GltfAlphaMode::Blend: {
            RenderState blended = RenderState::blended();
            blended.cull = cull;
            return blended;
        }
        case GltfAlphaMode::Opaque:
            break;
    }
    return RenderState{retroeng::render::queues::opaque, cull};
}

Material ReplacementSurface::apply(Material material) const {
    material.state = state();
    material.surface_maps = maps;
    if (maps) {
        material.emission = emission;
    }
    return material;
}

ReplacementSurface ReplacementSurface::with_light_floor(float floor) const {
    if (!(floor > 0.0f)) {
        return *this;
    }

    const float strength = maps && emission > 0.0f ? emission : 1.0f;
    constexpr int layers = retroeng::render::Renderer::surface_map_layers;
    const int w = colour.width;
    const int h = maps ? colour.height / layers : colour.height;
    const std::size_t size = static_cast<std::size_t>(w) * h * 4;
    std::vector<std::uint8_t> rgba(size * layers, 0);
    if (maps) {
        std::copy_n(colour.rgba.data(), size * layers, rgba.data());
    } else {
        std::copy_n(colour.rgba.data(), size, rgba.data());
        normal_layer(std::nullopt, 1.0f, w, h,
                     formats::MutableByteSpan{rgba.data() + size, size});
        orm_layer(std::nullopt, 1.0f, std::nullopt, 1.0f, 0.0f, w, h,
                  formats::MutableByteSpan{rgba.data() + size * 2, size});
        fill(formats::MutableByteSpan{rgba.data() + size * 3, size}, 0, 0, 0,
             255);
    }

    const float share = floor / strength;
    const float* linear = to_linear_table();
    std::uint8_t* emission_layer = rgba.data() + size * 3;
    for (std::size_t i = 0; i + 3 < size; i += 4) {
        for (int c = 0; c < 3; ++c) {
            emission_layer[i + static_cast<std::size_t>(c)] =
                to_srgb(linear[emission_layer[i + static_cast<std::size_t>(c)]] +
                        linear[rgba[i + static_cast<std::size_t>(c)]] *
                            share);
        }

        emission_layer[i + 3] = 255;
    }

    ReplacementSurface floored;
    floored.colour = HdTexture{w, h * layers, std::move(rgba)};
    floored.double_sided = double_sided;
    floored.alpha_mode = alpha_mode;
    floored.maps = true;
    floored.emission = strength;
    return floored;
}

std::uint32_t ReplacementSurface::pack_tangent(const Vec4& tangent,
                                               const Mat4& placement,
                                               bool mirrored) {
    retroeng::Vec3 t = placement.transform_direction(
        retroeng::Vec3{tangent.x, tangent.y, tangent.z});
    t = t.length_squared() > 1e-20f ? t.normalized()
                                    : retroeng::Vec3{0.0f, 0.0f, 0.0f};
    const auto byte = [](float v) {
        return static_cast<std::uint8_t>(std::clamp(
            static_cast<int>(std::round((v * 0.5f + 0.5f) * 255.0f)), 0, 255));
    };
    const bool positive = (tangent.w >= 0.0f) != mirrored;
    return retroeng::render::Vertex::rgba(
        byte(t.x), byte(t.y), byte(t.z),
        positive ? static_cast<std::uint8_t>(255)
                 : static_cast<std::uint8_t>(0));
}

ReplacementSurface ReplacementSurface::build(
    const std::string& path, const retroeng::GltfModel& model,
    const GltfMaterial& material) {
    return build(path, model.images, material);
}

ReplacementSurface ReplacementSurface::build(
    const std::string& path, const std::vector<GltfImage>& images,
    const GltfMaterial& material) {
    // DETAIL's size: each image boxed down as it is decoded (HdDetail).
    const int divisor = hd_detail::divisor(ModContent::detail());
    const auto image = [&](const std::optional<int>& index, const char* what,
                           hd_detail::Texels kind)
        -> std::optional<DecodedImage> {
        if (!index) {
            return std::nullopt;
        }
        const GltfImage& source = images.at(static_cast<std::size_t>(*index));
        if (std::optional<DecodedImage> decoded = decode(source.data)) {
            const hd_detail::DetailImage shrunk = hd_detail::shrink(
                hd_detail::DetailImage{decoded->width, decoded->height,
                                       std::move(decoded->rgba)},
                divisor, kind);
            return DecodedImage{shrunk.width, shrunk.height, shrunk.rgba};
        }

        retroeng::Log::warn(
            "Mods", path + ": material '" + material.name + "': its " + what +
                        " (" +
                        (source.mime_type.empty() ? std::string("image")
                                                  : source.mime_type) +
                        ") is neither a PNG nor a JPEG this reader takes; left "
                        "out");
        return std::nullopt;
    };

    const Vec4 factor = material.base_colour;
    const std::optional<DecodedImage> colour = image(
        material.base_colour_image, "base colour",
        material.alpha_mode == GltfAlphaMode::Opaque
            ? hd_detail::Texels::Opaque
            : hd_detail::Texels::Colour);
    std::vector<std::optional<DecodedImage>> maps;
    if (material.physical) {
        maps.push_back(image(material.normal_image, "normal map",
                             hd_detail::Texels::Normal));
        maps.push_back(
            image(material.metallic_roughness_image, "metallic-roughness map",
                  hd_detail::Texels::Data));
        maps.push_back(image(material.occlusion_image, "occlusion map",
                             hd_detail::Texels::Data));
        maps.push_back(image(material.emissive_image, "emissive map",
                             hd_detail::Texels::Opaque));
    }

    // One size for every layer: the base colour's, else the largest map's.
    int w = colour ? colour->width : 1;
    int h = colour ? colour->height : 1;
    if (!colour) {
        for (const std::optional<DecodedImage>& map : maps) {
            if (map && static_cast<long long>(map->width) * map->height >
                           static_cast<long long>(w) * h) {
                w = map->width;
                h = map->height;
            }
        }
    }

    const int layers = material.physical ? retroeng::render::Renderer::surface_map_layers : 1;
    const std::pair<int, int> fitted = fit_texture(w, h, layers);
    w = fitted.first;
    h = fitted.second;
    const std::size_t size = static_cast<std::size_t>(w) * h * 4;
    std::vector<std::uint8_t> rgba(size * layers);
    const formats::MutableByteSpan base0(rgba.data(), size);
    if (colour) {
        resize(*colour, w, h, base0);
        if (factor != Vec4::one()) {
            // The factor is linear; the texels are sRGB: multiply in linear
            // light.
            const float* linear = to_linear_table();
            for (std::size_t i = 0; i + 3 < size; i += 4) {
                base0[i] = to_srgb(linear[base0[i]] * factor.x);
                base0[i + 1] = to_srgb(linear[base0[i + 1]] * factor.y);
                base0[i + 2] = to_srgb(linear[base0[i + 2]] * factor.z);
                base0[i + 3] = static_cast<std::uint8_t>(std::clamp(
                    static_cast<int>(std::round(
                        static_cast<float>(base0[i + 3]) * factor.w)),
                    0, 255));
            }
        }
    } else {
        fill(base0, from_linear(factor.x), from_linear(factor.y),
             from_linear(factor.z),
             static_cast<std::uint8_t>(std::clamp(
                 static_cast<int>(std::round(factor.w * 255.0f)), 0, 255)));
    }

    alpha(base0, material.alpha_mode, material.alpha_cutoff);
    premultiply(base0, material.alpha_mode == GltfAlphaMode::Opaque);
    if (material.physical) {
        normal_layer(maps[0], material.normal_scale, w, h,
                     formats::MutableByteSpan(rgba).subspan(size, size));
        orm_layer(maps[2], material.occlusion_strength, maps[1],
                  material.roughness, material.metallic, w, h,
                  formats::MutableByteSpan(rgba).subspan(size * 2, size));
        emissive_layer(maps[3], material.emissive, w, h,
                       formats::MutableByteSpan(rgba).subspan(size * 3, size));
    }

    ReplacementSurface surface;
    surface.colour = HdTexture{w, h * layers, std::move(rgba)};
    surface.double_sided = material.double_sided;
    surface.alpha_mode = material.alpha_mode;
    surface.maps = material.physical;
    surface.emission = material.emissive_strength;
    return surface;
}

std::pair<int, int> ReplacementSurface::fit_texture(int w, int h, int layers) {
    const double scale =
        std::min(1.0, std::min(static_cast<double>(max_texture_side) / w,
                               static_cast<double>(max_texture_side) /
                                   (static_cast<long long>(h) * layers)));
    if (scale >= 1.0) {
        return {w, h};
    }

    return {std::clamp(static_cast<int>(w * scale), 1, max_texture_side),
            std::clamp(static_cast<int>(h * scale), 1,
                       max_texture_side / layers)};
}

std::optional<DecodedImage> ReplacementSurface::decode(
    const std::vector<std::uint8_t>& data) {
    try {
        if (std::optional<retroeng::platform::RgbaImage> png =
                retroeng::platform::decode_png(data)) {
            return DecodedImage{png->width, png->height, std::move(png->rgba)};
        }
    } catch (const std::exception& e) {
        retroeng::Log::warn("Mods", std::string("image: ") + e.what());
    }
    return std::nullopt;
}

void ReplacementSurface::alpha(formats::MutableByteSpan rgba,
                               GltfAlphaMode mode, float cutoff) {
    if (mode != GltfAlphaMode::Mask) {
        return;
    }

    const float c = std::clamp(cutoff, 1.0f / 255.0f, 254.0f / 255.0f);
    for (std::size_t i = 3; i < rgba.size; i += 4) {
        const float a = rgba[i] / 255.0f;
        const float moved = a < c ? a * 0.5f / c : 0.5f + (a - c) * 0.5f / (1.0f - c);
        rgba[i] = static_cast<std::uint8_t>(
            std::clamp(static_cast<int>(moved * 255.0f + 0.5f), 0, 255));
    }
}

}  // namespace skynet::mods
