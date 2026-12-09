// Port of SkyNet.Game/Weapons/LaserScope.cs.

#include "render/weapons/laser_scope.h"

#include <algorithm>

#include "formats/palette.h"
#include "render/level.h"

namespace skynet::weapons {

namespace {

struct Corner {
    int x = 0;
    int y = 0;
};

// Table 0x444a6: the screen's corner from the gun frame's, per animation
// frame.
constexpr std::array<Corner, 4> corners{{{79, 17}, {88, 20}, {79, 17}, {88, 20}}};

// /g only: [0x444c6] added before the 640 x 480 scaling.
constexpr Corner hires_shift{-2, -3};

// Palette::parse widened the VGA's 6 bits to 8.
constexpr int widened_bits = 2;

}  // namespace

bool LaserScope::shown(const ViewModelState& state) {
    return state.visible() && state.record == record;
}

bool LaserScope::live(const ViewModelState& state, ScopeCover cover) {
    return shown(state) && cover == ScopeCover::None;
}

retroeng::render::Rect LaserScope::area(int frame, HudArtSet set) {
    const int last = static_cast<int>(corners.size()) - 1;
    Corner corner = corners[static_cast<std::size_t>(std::clamp(frame, 0, last))];
    if (set == HudArtSet::HiRes) {
        corner.x += hires_shift.x;
        corner.y += hires_shift.y;
    }

    return retroeng::render::Rect(corner.x, corner.y, pixels_width,
                                  pixels_height);
}

std::array<std::uint8_t, 256> LaserScope::remap(
    const formats::Palette& palette) {
    std::array<std::uint8_t, 256> table{};
    for (int i = 0; i < formats::Palette::colors; ++i) {
        // Back to the VGA's 6 bits (Palette::parse widened them).
        const int light = ((palette.r(i) >> widened_bits) +
                           (palette.g(i) >> widened_bits) +
                           (palette.b(i) >> widened_bits)) /
                          3;
        table[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(std::clamp(dark - light * 2 / 5, bright, dark));
    }
    return table;
}

retroeng::Mat4 LaserScope::magnify(const retroeng::Vec2& crosshair,
                                   int frame_width, int frame_height,
                                   const retroeng::Vec2& scope) {
    const float w = static_cast<float>(frame_width);
    const float h = static_cast<float>(frame_height);
    const float kx = zoom * w / scope.x;
    const float ky = zoom * h / scope.y;
    const float cx = 2.0f * crosshair.x / w - 1.0f;
    const float cy = 1.0f - 2.0f * crosshair.y / h;

    // Row vectors: the w row moves the crosshair to the clip origin, scaled
    // with the rest.
    retroeng::Mat4 m = retroeng::Mat4::create_scale(retroeng::Vec3{kx, ky, 1.0f});
    m(3, 0) = -kx * cx;
    m(3, 1) = -ky * cy;
    return m;
}

std::uint8_t LaserScope::background(const formats::Palette& palette) {
    return remap(palette)[static_cast<std::size_t>(Level::night_sky_index)];
}

}  // namespace skynet::weapons
