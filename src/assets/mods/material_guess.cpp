#include "assets/mods/material_guess.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "retroeng/core/file_io.h"
#include "formats/texture_stack.h"

namespace skynet::mods {
namespace {

const std::map<std::string, SurfacePreset>& sky_net_picks() {
    static const std::map<std::string, SurfacePreset> picks = {
        // MAP.218's ceiling tiles: a cool grey, but plaster.
        {"381/001", SurfacePreset::Concrete},
        // A pale stone wall, not a panel.
        {"183/019", SurfacePreset::Concrete},
        // White walls with graffiti: paint over plaster.
        {"247/002", SurfacePreset::Painted},
        {"247/003", SurfacePreset::Painted},
        {"247/004", SurfacePreset::Painted},
        {"247/008", SurfacePreset::Painted},
        {"248/000", SurfacePreset::Painted},
        {"248/001", SurfacePreset::Painted},
        // Pin-ups: their skin passes for lamplight.
        {"267/002", SurfacePreset::Matte},
        {"267/003", SurfacePreset::Matte},
        // Framed paintings and film posters: busy, so the guess took them for
        // stone.
        {"378/000", SurfacePreset::Matte},
        {"378/001", SurfacePreset::Matte},
        {"378/002", SurfacePreset::Matte},
        {"378/003", SurfacePreset::Matte},
        {"378/004", SurfacePreset::Matte},
        {"378/005", SurfacePreset::Matte},
        {"378/006", SurfacePreset::Matte},
    };
    return picks;
}

const std::map<std::string, SurfacePreset>& future_shock_table() {
    static const std::map<std::string, SurfacePreset> picks = {
        // Barrels and drums: busy grey or green, but steel.
        {"204/000", SurfacePreset::Metal},
        {"204/001", SurfacePreset::Metal},
        {"204/002", SurfacePreset::Metal},
        {"204/003", SurfacePreset::Metal},
        {"206/000", SurfacePreset::Metal},
        {"213/010", SurfacePreset::Metal},
        // Wall panels the guess took for stone.
        {"215/021", SurfacePreset::Metal},
        {"288/080", SurfacePreset::Metal},
        {"289/013", SurfacePreset::Metal},
        {"289/062", SurfacePreset::Metal},
        {"289/092", SurfacePreset::Metal},
        {"289/096", SurfacePreset::Metal},
        // Bus and train fronts.
        {"411/001", SurfacePreset::Metal},
        {"411/004", SurfacePreset::Metal},
        {"411/005", SurfacePreset::Metal},
        {"411/007", SurfacePreset::Metal},
        {"411/008", SurfacePreset::Metal},
        {"413/000", SurfacePreset::Metal},
        {"413/001", SurfacePreset::Metal},
        {"413/002", SurfacePreset::Metal},
        {"414/005", SurfacePreset::Metal},
        {"415/004", SurfacePreset::Metal},
        // A first-aid box and a red and yellow door.
        {"214/007", SurfacePreset::Painted},
        {"289/093", SurfacePreset::Painted},
        // Brown rock, cliffs, carved faces and brick: not wood.
        {"300/000", SurfacePreset::Stone},
        {"300/005", SurfacePreset::Stone},
        {"300/020", SurfacePreset::Stone},
        {"300/030", SurfacePreset::Stone},
        {"302/000", SurfacePreset::Stone},
        {"302/005", SurfacePreset::Stone},
        {"302/020", SurfacePreset::Stone},
        {"302/030", SurfacePreset::Stone},
        {"401/000", SurfacePreset::Stone},
        {"401/002", SurfacePreset::Stone},
        {"402/000", SurfacePreset::Stone},
        {"402/001", SurfacePreset::Stone},
        {"402/002", SurfacePreset::Stone},
        {"402/010", SurfacePreset::Stone},
        {"407/001", SurfacePreset::Stone},
        {"412/001", SurfacePreset::Stone},
        {"412/002", SurfacePreset::Stone},
        {"412/004", SurfacePreset::Stone},
        {"412/006", SurfacePreset::Stone},
        // Marble and rock the guess took for metal.
        {"396/004", SurfacePreset::Stone},
        {"410/000", SurfacePreset::Stone},
        {"413/005", SurfacePreset::Stone},
        {"415/005", SurfacePreset::Stone},
        // Lamps: white or coloured light filling the record.
        {"229/001", SurfacePreset::Emissive},
        {"362/003", SurfacePreset::Emissive},
        {"370/002", SurfacePreset::Emissive},
        {"374/011", SurfacePreset::Emissive},
        {"423/000", SurfacePreset::Emissive},
        {"448/004", SurfacePreset::Emissive},
        {"448/005", SurfacePreset::Emissive},
        // Posters, signs, papers and a gun: pictures, not surfaces.
        {"201/003", SurfacePreset::Matte},
        {"227/005", SurfacePreset::Matte},
        {"378/000", SurfacePreset::Matte},
        {"378/001", SurfacePreset::Matte},
        {"378/002", SurfacePreset::Matte},
        {"378/003", SurfacePreset::Matte},
        {"378/004", SurfacePreset::Matte},
        {"378/005", SurfacePreset::Matte},
        {"378/006", SurfacePreset::Matte},
        {"391/008", SurfacePreset::Matte},
        {"393/001", SurfacePreset::Matte},
        {"408/004", SurfacePreset::Matte},
        {"417/000", SurfacePreset::Matte},
        {"418/000", SurfacePreset::Matte},
        {"431/002", SurfacePreset::Matte},
        {"456/002", SurfacePreset::Matte},
    };
    return picks;
}

bool all_digits(std::string_view text) {
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) {
               return std::isdigit(c) != 0;
           });
}

}  // namespace

const std::map<std::string, SurfacePreset>& MaterialGuess::hand_picks() {
    return sky_net_picks();
}

const std::map<std::string, SurfacePreset>&
MaterialGuess::future_shock_picks() {
    return future_shock_table();
}

const std::map<std::string, SurfacePreset>& MaterialGuess::picks_of(
    formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? future_shock_table()
                                                  : sky_net_picks();
}

MaterialGuess::Stats MaterialGuess::measure(formats::ByteSpan pixels, int width,
                                            int height,
                                            const formats::Palette& palette) {
    const std::size_t count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<float> luma(count);
    double sum = 0.0;
    double squares = 0.0;
    double saturation = 0.0;
    double red = 0.0;
    double blue = 0.0;
    double hue_x = 0.0;
    double hue_y = 0.0;
    int counted = 0;
    const std::size_t limit = std::min(count, pixels.size);
    for (std::size_t i = 0; i < limit; ++i) {
        if (pixels[i] == 0) {
            luma[i] = std::numeric_limits<float>::quiet_NaN();
            continue;
        }

        const float r = static_cast<float>(palette.r(pixels[i])) / 255.0f;
        const float g = static_cast<float>(palette.g(pixels[i])) / 255.0f;
        const float b = static_cast<float>(palette.b(pixels[i])) / 255.0f;
        const float l = 0.299f * r + 0.587f * g + 0.114f * b;
        const float top = std::max(r, std::max(g, b));
        const float s =
            top > 0.0f ? (top - std::min(r, std::min(g, b))) / top : 0.0f;
        luma[i] = l;
        sum += l;
        squares += static_cast<double>(l) * l;
        saturation += s;
        red += r;
        blue += b;
        ++counted;
        if (s >= saturated_texel) {
            const double radians =
                static_cast<double>(hue_of(r, g, b)) * 3.14159265358979323846 /
                180.0;
            hue_x += static_cast<double>(s) * std::cos(radians);
            hue_y += static_cast<double>(s) * std::sin(radians);
        }
    }

    if (counted == 0) {
        Stats stats;
        stats.holes = 1.0f;
        return stats;
    }

    const double mean = sum / counted;
    Stats stats;
    stats.brightness = static_cast<float>(mean);
    stats.contrast = static_cast<float>(
        std::sqrt(std::max(squares / counted - mean * mean, 0.0)));
    stats.busy = busy(luma, width, height);
    stats.saturation = static_cast<float>(saturation / counted);
    stats.hue = hue_x * hue_x + hue_y * hue_y > 1e-6
                    ? static_cast<float>(
                          std::fmod(std::atan2(hue_y, hue_x) *
                                        180.0 / 3.14159265358979323846 +
                                    360.0,
                                    360.0))
                    : -1.0f;
    stats.blue = static_cast<float>((blue - red) / counted);
    stats.holes =
        1.0f - static_cast<float>(counted) /
                   static_cast<float>(std::max<std::size_t>(count, 1));
    return stats;
}

float MaterialGuess::busy(const std::vector<float>& luma, int width,
                          int height) {
    double steps = 0.0;
    int pairs = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t here_at = static_cast<std::size_t>(y) *
                                            static_cast<std::size_t>(width) +
                                        static_cast<std::size_t>(x);
            const float here = luma[here_at];
            if (x + 1 < width && !std::isnan(here) &&
                !std::isnan(luma[here_at + 1])) {
                steps += std::fabs(static_cast<double>(here) -
                                   luma[here_at + 1]);
                ++pairs;
            }

            if (y + 1 < height && !std::isnan(here) &&
                !std::isnan(luma[here_at + static_cast<std::size_t>(width)])) {
                steps += std::fabs(static_cast<double>(here) -
                                   luma[here_at +
                                        static_cast<std::size_t>(width)]);
                ++pairs;
            }
        }
    }
    return pairs > 0 ? static_cast<float>(steps / pairs) : 0.0f;
}

float MaterialGuess::hue_of(float r, float g, float b) {
    const float top = std::max(r, std::max(g, b));
    const float delta = top - std::min(r, std::min(g, b));
    if (delta <= 0.0f) {
        return 0.0f;
    }

    const float h = top == r ? std::fmod((g - b) / delta, 6.0f)
                            : top == g ? (b - r) / delta + 2.0f
                                       : (r - g) / delta + 4.0f;
    return std::fmod(h * 60.0f + 360.0f, 360.0f);
}

SurfacePreset MaterialGuess::guess(const Stats& stats,
                                   const EmissionResult& emission) {
    // Lamps: a little, whitish light (posters and faces light up more, and
    // warmer); screens: a green, cyan or blue light.
    const retroeng::Vec3& c = emission.mean_lit_colour;
    const float top = std::max(c.x, std::max(c.y, c.z));
    const float lit_saturation =
        top > 0.0f ? (top - std::min(c.x, std::min(c.y, c.z))) / top : 0.0f;
    if (emission.emissive && lit_saturation >= screen_saturation_min) {
        const float hue = hue_of(c.x, c.y, c.z);
        if (hue >= screen_hue_min && hue <= screen_hue_max) {
            return SurfacePreset::Glass;
        }
    }

    // A lamp sits in a dull, darkish record (posters and faces are lit too,
    // but bright and coloured).
    if (emission.emissive && emission.lit_fraction <= lamp_fraction_max &&
        lit_saturation < lamp_saturation_max &&
        stats.saturation < lamp_record_saturation_max &&
        stats.brightness <= lamp_record_brightness_max) {
        return SurfacePreset::Emissive;
    }

    if (stats.holes >= cut_out_min) {
        return SurfacePreset::Matte;
    }

    const float rough = stats.busy / std::max(stats.brightness, dark_floor);

    if (stats.hue >= wood_hue_min && stats.hue <= wood_hue_max &&
        stats.saturation >= wood_saturation_min &&
        stats.saturation <= wood_saturation_max &&
        stats.brightness <= wood_brightness_max) {
        return SurfacePreset::Wood;
    }

    if (stats.saturation < grey_max && rough < metal_rough_max &&
        stats.contrast >= metal_contrast_min &&
        stats.blue >= metal_blue_min &&
        stats.brightness >= metal_brightness_min &&
        stats.brightness <= metal_brightness_max) {
        return SurfacePreset::Metal;
    }

    if (stats.saturation >= paint_saturation_min &&
        rough < paint_rough_max && stats.contrast >= paint_contrast_min) {
        return SurfacePreset::Painted;
    }

    if (stats.saturation < stone_saturation_max && rough >= stone_rough_min) {
        return stats.contrast >= stone_contrast_min ? SurfacePreset::Stone
                                                    : SurfacePreset::Concrete;
    }

    if (stats.saturation < grey_max && rough >= concrete_rough_min) {
        return SurfacePreset::Concrete;
    }

    return SurfacePreset::Matte;
}

MaterialTable MaterialGuess::generate(
    const formats::GameData& data,
    const std::function<void(const std::string&)>& report) {
    const std::optional<formats::Palette> palette = data.load_palette();
    if (!palette) {
        throw std::invalid_argument("no game palette");
    }
    const std::vector<bool> lit_table =
        EmissionClassifier::lit_table(*palette);

    MaterialTable table;
    table.default_surface = Surface(SurfacePreset::Matte);
    for (const int bank : banks(data)) {
        char name[16];
        std::snprintf(name, sizeof(name), "TEXTURE.%03d", bank);
        const std::optional<std::vector<std::uint8_t>> bytes =
            data.read_loose(name);
        if (!bytes) {
            continue;
        }

        for (const formats::TextureStackRecord& record :
             formats::TextureStack::records(bank, formats::ByteSpan(*bytes))) {
            if (record.sprite) {
                continue;
            }

            const std::size_t size =
                static_cast<std::size_t>(record.width) *
                static_cast<std::size_t>(record.height);
            const formats::ByteSpan first(
                record.pixels.data(),
                std::min(record.pixels.size(), size));
            const Stats stats =
                measure(first, record.width, record.height, *palette);
            const EmissionResult emission =
                EmissionClassifier::classify(first, *palette,
                                                       lit_table);
            const SurfacePreset preset = guess(stats, emission);
            if (report) {
                char line[192];
                std::snprintf(
                    line, sizeof(line),
                    "%s %s L%.2f C%.2f B%.3f S%.2f H%.0f U%.2f F%.3f",
                    MaterialTable::key(bank, record.index).c_str(),
                    MaterialTable::name_of(preset).c_str(), stats.brightness,
                    stats.contrast, stats.busy, stats.saturation, stats.hue,
                    stats.blue,
                    emission.emissive ? emission.lit_fraction : 0.0f);
                report(line);
            }
            if (preset != SurfacePreset::Matte) {
                table = table.with_texture(bank, record.index,
                                           Surface(preset));
            }
        }
    }

    for (const auto& [key, preset] : picks_of(data.game())) {
        const std::size_t slash = key.find('/');
        const int bank =
            std::stoi(key.substr(0, slash));
        const int record =
            std::stoi(key.substr(slash + 1));
        table = table.with_texture(
            bank, record,
            preset == SurfacePreset::Matte
                ? std::optional<Surface>()
                : std::optional<Surface>(Surface(preset)));
    }

    return table;
}

std::vector<int> MaterialGuess::banks(const formats::GameData& data) {
    std::set<int> found;
    for (const std::string& file : retroeng::list_files(data.dir())) {
        const std::string name = retroeng::path_file_name(file);
        if (name.size() < 9) {  // "TEXTURE." + a digit
            continue;
        }
        std::string prefix = name.substr(0, 8);
        std::transform(prefix.begin(), prefix.end(), prefix.begin(),
                       [](unsigned char c) {
                           return static_cast<char>(std::toupper(c));
                       });
        if (prefix != "TEXTURE.") {
            continue;
        }

        const std::string_view number(name.data() + 8, name.size() - 8);
        if (!all_digits(number) || number.size() > 9) {
            continue;
        }
        const long long value = std::stoll(std::string(number));
        if (value <= std::numeric_limits<int>::max()) {
            found.insert(static_cast<int>(value));
        }
    }
    return std::vector<int>(found.begin(), found.end());
}

}  // namespace skynet::mods
