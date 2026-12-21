// Port of SkyNet.Game/Menu/ViewStyles.cs.

#include "ui/menu/view_styles.h"

#include <cctype>
#include <iterator>

namespace skynet::menu {

using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::AsciiColour;
using retroeng::render::AsciiFont;
using retroeng::render::AsciiStyle;
using retroeng::render::AsciiTint;
using retroeng::render::EngravingStyle;
using retroeng::render::Renderer;
using retroeng::render::RenderStyle;
using retroeng::render::ViewMode;

namespace {

std::string lower_ascii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string upper_ascii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<char>(
            std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

template <typename T, std::size_t N>
T step_in(const T (&order)[N], T value, int step) {
    int index = -1;
    for (int i = 0; i < static_cast<int>(N); ++i) {
        if (order[i] == value) {
            index = i;
            break;
        }
    }
    const int n = static_cast<int>(N);
    const int at = index < 0 ? 0 : ((index + step) % n + n) % n;
    return order[at];
}

}  // namespace

const std::vector<std::string>& ViewStyles::words() {
    static const std::vector<std::string> value{"default", "ascii",
                                                "engraving"};
    return value;
}

const std::vector<std::string>& ViewStyles::colour_words() {
    static const std::vector<std::string> value{"source", "green", "amber"};
    return value;
}

std::optional<RenderStyle> ViewStyles::style_from(std::string_view word) {
    const std::string key = lower_ascii(word);
    if (key == "default") {
        return RenderStyle::Default;
    }
    if (key == "ascii") {
        return RenderStyle::Ascii;
    }
    if (key == "engraving") {
        return RenderStyle::Engraving;
    }
    return std::nullopt;
}

std::optional<AsciiColour> ViewStyles::colour_from(std::string_view word) {
    const std::string key = lower_ascii(word);
    if (key == "source") {
        return AsciiColour::Source;
    }
    if (key == "green") {
        return AsciiColour::Green;
    }
    if (key == "amber") {
        return AsciiColour::Amber;
    }
    return std::nullopt;
}

std::optional<ViewMode> ViewStyles::view_from(std::string_view word) {
    const std::string key = lower_ascii(word);
    for (const ViewMode mode :
         {ViewMode::Normal, ViewMode::Wireframe, ViewMode::Unlit}) {
        if (key == view_word(mode)) {
            return mode;
        }
    }
    return std::nullopt;
}

std::string ViewStyles::view_word(ViewMode mode) {
    switch (mode) {
        case ViewMode::Wireframe:
            return "wireframe";
        case ViewMode::Unlit:
            return "unlit";
        case ViewMode::Normal:
            break;
    }
    return "normal";
}

RenderStyle ViewStyles::step(RenderStyle s, int step) {
    const RenderStyle order[] = {RenderStyle::Default, RenderStyle::Ascii,
                                 RenderStyle::Engraving};
    return step_in(order, s, step);
}

AsciiColour ViewStyles::step(AsciiColour c, int step) {
    const AsciiColour order[] = {AsciiColour::Source, AsciiColour::Green,
                                 AsciiColour::Amber};
    return step_in(order, c, step);
}

std::string ViewStyles::name(RenderStyle s) {
    switch (s) {
        case RenderStyle::Ascii:
            return "RETRO ASCII";
        case RenderStyle::Engraving:
            return "ENGRAVING";
        case RenderStyle::Default:
            break;
    }
    return "DEFAULT";
}

std::string ViewStyles::name(AsciiColour c) {
    switch (c) {
        case AsciiColour::Source:
            return "FULL COLOUR";
        case AsciiColour::Green:
            return upper_ascii("green");
        case AsciiColour::Amber:
            return upper_ascii("amber");
    }
    return "FULL COLOUR";
}

AsciiStyle ViewStyles::ascii(AsciiColour colour) {
    AsciiStyle style;
    style.colour = colour;
    style.font = AsciiFont::Small;
    style.cell_width = ascii_cell_width;
    style.cell_height = ascii_cell_height;
    style.rows = ascii_rows;
    style.backdrop = ascii_backdrop;
    style.ink_tint = AsciiTint::Pixel;
    style.backdrop_tint = AsciiTint::Pixel;
    style.black_level = ascii_black;
    style.white_level = ascii_white;
    style.gain = ascii_gain;
    style.edges = false;
    return style;
}

EngravingStyle ViewStyles::engraving() {
    EngravingStyle style;
    style.up = Vec3{0.0f, 1.0f, 0.0f};
    style.brightness = engraving_brightness;
    return style;
}

void ViewStyles::apply(Renderer& renderer, const settings::MenuSettings& s) {
    renderer.set_ascii(ascii(s.ascii_colour));
    renderer.set_engraving(engraving());
    renderer.set_style(s.style);
}

}  // namespace skynet::menu
