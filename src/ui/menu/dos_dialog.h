#pragma once

// Port of DosDialog in SkyNet.Game/Menu/DisplayScreen.cs: the dialogs the port
// has no DOS art for are composed from OPTIONS.IMG's stone, its MUSIC well and
// the menu fonts. (The DISPLAY screen itself is display_screen.h.)

#include <string_view>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "ui/menu/menu_layout.h"

namespace skynet::menu {

class MenuPainter;

/// The port's own panels and buttons, in the DISPLAY screen's make.
class DosDialog {
public:
    /// A clean patch of OPTIONS.IMG's stone (top left, beside the title).
    static constexpr retroeng::render::Rect stone{3, 3, 56, 17};
    /// OPTIONS.IMG's MUSIC well (the dark value box).
    static constexpr retroeng::render::Rect well = MenuLayout::options_music;

    static constexpr retroeng::Vec4 dark{0.05f, 0.08f, 0.08f, 1.0f};
    static constexpr retroeng::Vec4 light{0.45f, 0.55f, 0.55f, 1.0f};
    static constexpr retroeng::Vec4 pending{1.0f, 0.85f, 0.4f, 1.0f};
    /// A disabled button or row.
    static constexpr retroeng::Vec4 greyed{0.45f, 0.5f, 0.5f, 1.0f};

    static constexpr std::string_view title_font = "FONT0003.FNT";
    static constexpr std::string_view font = "FONT0004.FNT";

    /// The stone tiled over `r` and a raised bevel.
    static void panel(MenuPainter& p, const retroeng::render::Rect& r);

    /// The stone tiled over `r` alone (covering DOS's baked caption and
    /// buttons with a clean patch, as DETAIL's GAMEPLAY does).
    static void plain(MenuPainter& p, const retroeng::render::Rect& r);

    /// A one-pixel bevel: light top-left and dark bottom-right (raised), or
    /// the other way.
    static void bevel(MenuPainter& p, const retroeng::render::Rect& r,
                      bool raised);

    /// A value box: OPTIONS.IMG's dark well stretched over `r`.
    static void box(MenuPainter& p, const retroeng::render::Rect& r);

    /// A button with no art: the stone, a bevel and its caption in the title
    /// font.
    static void button(MenuPainter& p, const retroeng::render::Rect& r,
                       std::string_view caption, bool enabled = true);
};

}  // namespace skynet::menu
