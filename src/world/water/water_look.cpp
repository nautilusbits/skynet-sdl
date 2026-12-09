#include "world/water/water_look.h"

#include <algorithm>
#include <array>

#include "formats/game_data.h"
#include "formats/palette.h"
#include "world/water/water_level.h"

namespace skynet::water {

WaterLook WaterLook::load(const formats::GameData& data,
                          const formats::Palette& palette,
                          const WaterLevel& water) {
    WaterLook look;

    if (auto bytes = data.read_loose(water.haze_file())) {
        if (auto haze = formats::HazeTable::parse(*bytes)) {
            std::vector<std::uint8_t> row =
                haze->row(water.haze_row()).to_vector();
            if (auto fitted = fit(palette, [&palette, &row](int index) {
                    const int mapped = row[static_cast<std::size_t>(index)];
                    return Rgb{palette.r(mapped), palette.g(mapped),
                               palette.b(mapped)};
                })) {
                look.surface = *fitted;
            }
            look.remap = std::move(row);
        }
    }

    if (auto col = data.col_bytes(underwater_palette)) {
        if (auto wet = formats::Palette::parse(*col)) {
            if (auto fitted = fit(palette, [&wet](int index) {
                    return Rgb{wet->r(index), wet->g(index), wet->b(index)};
                })) {
                look.underwater = *fitted;
            }
        }
    }

    return look;
}

std::optional<retroeng::Vec4> WaterLook::fit(
    const formats::Palette& palette,
    const std::function<Rgb(int)>& target) {
    std::array<float, 3> a{};
    std::array<float, 3> b{};
    for (int ch = 0; ch < 3; ++ch) {
        double sx = 0.0;
        double sy = 0.0;
        double sxx = 0.0;
        double sxy = 0.0;
        for (int i = 0; i < formats::Palette::colors; ++i) {
            const Rgb d = target(i);
            const double x = ch == 0 ? palette.r(i)
                            : ch == 1 ? palette.g(i)
                                      : palette.b(i);
            const double y = ch == 0 ? d.r : ch == 1 ? d.g : d.b;
            sx += x;
            sy += y;
            sxx += x * x;
            sxy += x * y;
        }

        const double n = formats::Palette::colors;
        const double den = n * sxx - sx * sx;
        const double slope = den == 0.0 ? 1.0 : (n * sxy - sx * sy) / den;
        a[static_cast<std::size_t>(ch)] = static_cast<float>(slope);
        b[static_cast<std::size_t>(ch)] =
            static_cast<float>((sy - slope * sx) / n);
    }

    const float alpha = 1.0f - (a[0] + a[1] + a[2]) / 3.0f;
    if (alpha <= 1e-3f || alpha > 1.0f) {
        return std::nullopt;
    }

    return retroeng::Vec4{
        std::clamp(b[0] / alpha / 255.0f, 0.0f, 1.0f),
        std::clamp(b[1] / alpha / 255.0f, 0.0f, 1.0f),
        std::clamp(b[2] / alpha / 255.0f, 0.0f, 1.0f), alpha};
}

}  // namespace skynet::water
