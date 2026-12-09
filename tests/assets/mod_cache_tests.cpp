// Port of the C# port's Mods tests for the map-crossing caches and DETAIL's HD
// texture quality: ScopedCacheTests, HdDetailTests (KeptBudget is the
// engine's UseLru, tested there).

#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "render/level.h"
#include "assets/mods/hd_detail.h"
#include "assets/mods/kept_surfaces.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/replacement_surface.h"
#include "assets/mods/scoped_cache.h"

namespace skynet_tests {

using skynet::Detail;
using skynet::mods::KeptSurfaces;
using skynet::mods::ReplacementSurface;
using skynet::mods::ScopedCache;
using skynet::mods::hd_detail::DetailImage;
using skynet::mods::hd_detail::Texels;

namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint8_t encode(float n) {
    return static_cast<std::uint8_t>(std::lround(127.5f + 127.5f * n));
}

DetailImage image(int width, int height, Bytes rgba) {
    DetailImage made;
    made.width = width;
    made.height = height;
    made.rgba = std::move(rgba);
    return made;
}

// ScopedCache: meshes a map's scope owns, built once and again after the
// map's release (no stale handle drawn).

void scoped_cache_test() {
    ScopedCache<std::string, int> cache;
    int builds = 0;
    const auto build = [&builds](const std::string&) { return ++builds; };

    // Built once while its map lasts.
    CHECK_EQ(1, cache.get("medkit", build));
    CHECK_EQ(1, cache.get("medkit", build));
    CHECK_EQ(1, builds);
    CHECK(cache.contains("medkit"));

    // A released map makes the next draw build again: a drop's model made on
    // MAP.210 is destroyed with its scope, so MAP.211 must not draw it.
    cache.release();
    CHECK(!cache.contains("medkit"));
    CHECK_EQ(2, cache.get("medkit", build));
    CHECK_EQ(std::size_t{1}, cache.values().size());
}

// HdDetail: DETAIL's HD texture quality, shrunk with a box filter (colour in
// linear light weighted by alpha, normals made unit again).

void hd_detail_test() {
    CHECK_EQ(1, skynet::mods::hd_detail::divisor(Detail::High));
    CHECK_EQ(2, skynet::mods::hd_detail::divisor(Detail::Medium));
    CHECK_EQ(4, skynet::mods::hd_detail::divisor(Detail::Low));

    // A record's texture keeps a whole scale.
    CHECK_EQ(4, skynet::mods::hd_detail::factor(4, Detail::Low));
    CHECK_EQ(2, skynet::mods::hd_detail::factor(4, Detail::Medium));
    CHECK_EQ(1, skynet::mods::hd_detail::factor(4, Detail::High));
    CHECK_EQ(2, skynet::mods::hd_detail::factor(2, Detail::Low));
    CHECK_EQ(2, skynet::mods::hd_detail::factor(6, Detail::Low));
    CHECK_EQ(1, skynet::mods::hd_detail::factor(3, Detail::Medium));
    CHECK_EQ(1, skynet::mods::hd_detail::factor(1, Detail::Low));
    CHECK_EQ(1, skynet::mods::hd_detail::factor(0, Detail::Low));

        const auto shrink = [](const Bytes& rgba, int w, int h, int nw, int nh,
                           Texels kind) {
        return skynet::mods::hd_detail::shrink_rgba(rgba.data(), w, h,
                                                          nw, nh, kind);
    };

    // Colour averages in linear light: half black, half white is 0.5 linear,
    // sRGB 188, not 128.
    {
        const Bytes pixels{0,   0,   0,   255, 255, 255, 255, 255,
                           0,   0,   0,   255, 255, 255, 255, 255};
        const Bytes grey{188, 188, 188, 255};
        CHECK(shrink(pixels, 2, 2, 1, 1, Texels::Colour) == grey);
    }

    // Colour is weighted by alpha, so clear texels leave no fringe.
    {
        const Bytes pixels{255, 0, 0, 255, 0, 255, 0, 0};
        const Bytes red_half{255, 0, 0, 128};
        CHECK(shrink(pixels, 2, 1, 1, 1, Texels::Colour) == red_half);
    }

    // Opaque colour ignores alpha.
    {
        const Bytes pixels{255, 0, 0, 255, 0, 0, 255, 0};
        const Bytes opaque = shrink(pixels, 2, 1, 1, 1, Texels::Opaque);
        CHECK_EQ(188, opaque.at(0));
        CHECK_EQ(std::uint8_t{0}, opaque.at(1));
        CHECK_EQ(188, opaque.at(2));
        CHECK_EQ(std::uint8_t{255}, opaque.at(3));
    }

    // Data averages the bytes.
    {
        const Bytes pixels{0, 10, 200, 0, 255, 30, 100, 255};
        const Bytes mean{128, 20, 150, 128};
        CHECK(shrink(pixels, 2, 1, 1, 1, Texels::Data) == mean);
    }

    // Normals are averaged then made unit again: (0.6, 0, 0.8) and
    // (-0.6, 0, 0.8) mean (0, 0, 0.8), flat once unit.
    {
        const Bytes pixels{encode(0.6f), 128,     encode(0.8f), 255,
                           encode(-0.6f), 128,    encode(0.8f), 255};
        const Bytes flat{128, 128, 255, 255};
        CHECK(shrink(pixels, 2, 1, 1, 1, Texels::Normal) == flat);
    }

    // A tilted normal stays unit length.
    {
        const Bytes pixels{encode(0.6f),  128, encode(0.8f), 255,
                           encode(0.0f),  128, encode(1.0f), 255};
        const Bytes normal = shrink(pixels, 2, 1, 1, 1, Texels::Normal);
        const float x = static_cast<float>(normal.at(0)) / 127.5f - 1.0f;
        const float y = static_cast<float>(normal.at(1)) / 127.5f - 1.0f;
        const float z = static_cast<float>(normal.at(2)) / 127.5f - 1.0f;
        const float length = std::sqrt(x * x + y * y + z * z);
        CHECK((length > 0.99f && length < 1.01f));
        CHECK(x > 0.25f);
    }

    // An uneven side takes every texel once: 3 x 1 to 1 x 1 takes all three.
    {
        const Bytes pixels{0, 0, 0, 0, 30, 0, 0, 0, 60, 0, 0, 0};
        CHECK_EQ(30, shrink(pixels, 3, 1, 1, 1, Texels::Data).at(0));
    }

    // An image shrinks to at least one texel.
    {
        const Bytes pixels{10, 10, 10, 10, 30, 30, 30, 30};
        const Bytes mean{20, 20, 20, 20};
        const DetailImage shrunk = skynet::mods::hd_detail::shrink(
            image(2, 1, pixels), 4, Texels::Data);
        CHECK_EQ(1, shrunk.width);
        CHECK_EQ(1, shrunk.height);
        CHECK(shrunk.rgba == mean);
    }

    // HIGH returns the image itself.
    {
        const DetailImage shrunk = skynet::mods::hd_detail::shrink(
            image(2, 1, Bytes(8)), 1, Texels::Data);
        CHECK_EQ(2, shrunk.width);
        CHECK_EQ(1, shrunk.height);
        CHECK(shrunk.rgba == Bytes(8));
    }
}

// KeptSurfaces: a surface's colour texture made once and kept across maps
// (handles made without a GPU: the logic, not the upload).
void kept_surfaces_test() {
    std::vector<ReplacementSurface> surfaces(3);
    for (ReplacementSurface& surface : surfaces) {
        surface.colour.width = 4;
        surface.colour.height = 4;
        surface.colour.rgba.assign(4 * 4 * 4, 255);
    }

    KeptSurfaces kept(nullptr, retroeng::render::TextureHandle{1, 1});
    kept.before_map();
    CHECK_EQ(KeptSurfaces::spares, kept.spare_count());
    CHECK_EQ(0, kept.count());

    // Made from a spare on first use, kept from then on.
    const std::optional<retroeng::render::TextureHandle> first =
        kept.texture(surfaces[0]);
    CHECK(first.has_value());
    CHECK(kept.holds(surfaces[0]));
    CHECK(!kept.holds(surfaces[1]));
    CHECK_EQ(KeptSurfaces::spares - 1, kept.spare_count());
    CHECK_EQ(1, kept.count());
    CHECK_EQ(64LL * 4 / 3, kept.bytes());

    // Asked again: the same texture, no spare used.
    const std::optional<retroeng::render::TextureHandle> again =
        kept.texture(surfaces[0]);
    CHECK((first.has_value() && again.has_value() &&
           again->index == first->index));
    CHECK_EQ(KeptSurfaces::spares - 1, kept.spare_count());
    CHECK_EQ(1, kept.count());

    // A new map refills the spares and keeps what it used.
    kept.before_map();
    CHECK_EQ(KeptSurfaces::spares, kept.spare_count());
    CHECK(kept.texture(surfaces[1]).has_value());
    CHECK(kept.texture(surfaces[2]).has_value());
    kept.trim();
    CHECK_EQ(3, kept.count());

    // No spare left: the caller makes one in the map's scope.
    {
        std::vector<ReplacementSurface> many(KeptSurfaces::spares + 1);
        for (ReplacementSurface& surface : many) {
            surface.colour.width = 4;
            surface.colour.height = 4;
            surface.colour.rgba.assign(64, 255);
        }
        KeptSurfaces full(nullptr, retroeng::render::TextureHandle{1, 1});
        full.before_map();
        int made = 0;
        for (ReplacementSurface& surface : many) {
            made += full.texture(surface).has_value() ? 1 : 0;
        }
        CHECK_EQ(KeptSurfaces::spares, made);
        CHECK_EQ(0, full.spare_count());
    }

    // DETAIL changed: every kept colour texture goes (made again at the new
    // size on use).
    skynet::mods::ModContent::use_detail(skynet::Detail::Low);
    kept.before_map();
    CHECK_EQ(0, kept.count());
    CHECK(!kept.holds(surfaces[0]));
    skynet::mods::ModContent::use_detail(skynet::Detail::High);
    CHECK(kept.texture(surfaces[0]).has_value());
    CHECK(kept.holds(surfaces[0]));
}

}  // namespace

TEST_SUITE("mod_cache") {

TEST_CASE("mod_cache: scoped cache test") {
    scoped_cache_test();
}

TEST_CASE("mod_cache: hd detail test") {
    hd_detail_test();
}

TEST_CASE("mod_cache: kept surfaces test") {
    kept_surfaces_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
