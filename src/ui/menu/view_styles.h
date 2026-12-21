#pragma once

// Port of SkyNet.Game/Menu/ViewStyles.cs: DISPLAY's RENDERER and ASCII COLOUR,
// the engine's view styles (DEFAULT, RETRO ASCII, ENGRAVING)
// with parameters fitted to SkyNET's world (a soldier is about 80 units tall)
// and dark night maps. The styles draw the world only; the HUD and menus stay as they are.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/render_style.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view_mode.h"
#include "settings/menu_settings.h"

namespace skynet::menu {

class ViewStyles {
public:
    /// The night maps are dark: the glyph ramp starts lower and tops out
    /// earlier than the engine's.
    static constexpr float ascii_black = 0.03f;
    static constexpr float ascii_white = 0.4f;
    static constexpr float ascii_gain = 1.2f;
    /// Cell rows at any resolution: the small font (3 x 5 glyphs in 4 x 6
    /// cells) at 1280 x 800, 800 / 6 rows, kept for every frame height (the
    /// engine scales the cells, fractionally).
    static constexpr int ascii_rows = 133;
    static constexpr int ascii_cell_width = 4;
    static constexpr int ascii_cell_height = 6;
    /// The cell's own colour, dimmed, behind its glyph: the picture stays
    /// readable between the glyphs.
    static constexpr float ascii_backdrop = 1.0f;

    /// The night maps are dark: brightened before the cut, or the print would
    /// be solid ink.
    static constexpr float engraving_brightness = 0.25f;

    /// The console's `renderer` help.
    static constexpr const char* renderer_help =
        "DISPLAY's RENDERER: the world as is, as ASCII glyphs or as an "
        "engraving (no argument: the next); the ASCII colour. view: the "
        "engine's debug view, this run only (not saved)";

    /// The console's and `--renderer`'s words.
    static const std::vector<std::string>& words();
    static const std::vector<std::string>& colour_words();

    /// The style a word names (case-insensitive), nullopt when none.
    static std::optional<settings::RenderStyle> style_from(std::string_view word);
    /// The colour a word names (case-insensitive), nullopt when none.
    static std::optional<settings::AsciiColour> colour_from(std::string_view word);
    /// The debug view a word names (case-insensitive), nullopt when none.
    static std::optional<retroeng::render::ViewMode> view_from(
        std::string_view word);
    /// The console's word for a debug view.
    static std::string view_word(retroeng::render::ViewMode mode);

    static settings::RenderStyle step(settings::RenderStyle s, int step);
    static settings::AsciiColour step(settings::AsciiColour c, int step);

    static std::string name(settings::RenderStyle s);
    static std::string name(settings::AsciiColour c);

    /// RETRO ASCII in `colour`, ascii_rows rows, the ramp fitted to the dark
    /// maps.
    static retroeng::render::AsciiStyle ascii(settings::AsciiColour colour);
    /// ENGRAVING: the engine's wood engraving with its lines level in SkyNET's
    /// Y-up world.
    static retroeng::render::EngravingStyle engraving();

    /// The settings' style on the main view (both eyes in stereo), read by the
    /// next frame.
    static void apply(retroeng::render::Renderer& renderer, const settings::MenuSettings& s);
};

}  // namespace skynet::menu
