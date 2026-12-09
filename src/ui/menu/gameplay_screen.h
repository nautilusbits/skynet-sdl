#pragma once

// Port of SkyNet.Game/Menu/GameplayScreen.cs: GAMEPLAY (OPTIONS -> DETAIL ->
// GAMEPLAY, where DOS's RESOLUTION pair was), the port's own screen in the
// DISPLAY screen's make: rows of game rules, each applied and saved at once,
// and a hint line for the highlighted row. Rows: ROBOT AI (CLASSIC: DOS's
// robots; IMPROVED: smarter movement and fire), FULL PICKUPS (TAKE: DOS's;
// LEAVE: items whose stat is full stay on the ground), MUSIC (ORIGINAL: the
// port's synth; SOUNDFONT: a .sf2 from the soundfonts folder, issue #70) and
// SOUNDFONT (which .sf2; NONE, greyed, when the folder has none, and MUSIC
// stays ORIGINAL).
//
//   +-------- GAMEPLAY --------+
//   | ROBOT AI     [IMPROVED]  |  <- rows, DisplayScreen's pitch
//   | ...room for more rows... |
//   | hint of the row          |
//   |                   [EXIT] |
//   +--------------------------+

#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"

#include "ui/menu/display_screen.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

class GameplayScreen final : public PanelScreen {
public:
    /// DETAIL's button to here.
    static constexpr std::string_view caption = "GAMEPLAY";

    static constexpr LayoutSize panel_size{DisplayScreen::panel_size.width, 112};
    static constexpr retroeng::render::Rect exit_rect{
        panel_size.width - MenuLayout::options_exit.width,
        panel_size.height - MenuLayout::options_exit.height - 4,
        MenuLayout::options_exit.width, MenuLayout::options_exit.height};
    static constexpr retroeng::render::Rect hint_rect{
        4, exit_rect.y - 14, panel_size.width - 8, 10};

    /// A row of the screen: its id and its label.
    struct Row {
        std::string_view id;
        std::string_view label;
    };
    /// The row ids, top to bottom, and their labels.
    static constexpr std::array<Row, 4> rows{{{"robotai", "ROBOT AI"},
                                              {"fullpickups", "FULL PICKUPS"},
                                              {"music", "MUSIC"},
                                              {"soundfont", "SOUNDFONT"}}};

    GameplayScreen();

    std::string name() const override { return "gameplay"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

    /// The text of a row's value box.
    std::string value(std::string_view id) const;

    /// The hint line for a row as it is set.
    std::string hint_of(std::string_view id) const;

private:
    /// A two-value row: every step (left, right, Accept, a click) flips it.
    void row(int i, std::function<void()> flip);
    void live(const std::function<void()>& change);
    /// MUSIC: ORIGINAL <-> SOUNDFONT; without a .sf2 it stays ORIGINAL (the
    /// hint says why).
    void flip_music();
    /// SOUNDFONT: the next or previous .sf2, wrapping.
    void step_font(int step);
    /// The setting's .sf2 in the list; 0 when it is not there (the first
    /// found plays).
    int font_index() const;

    /// Where a SOUNDFONT comes from, said when the folder has none.
    static constexpr std::string_view no_sound_font_hint =
        "PUT .SF2 FILES IN SOUNDFONTS";
    static constexpr retroeng::Vec4 greyed{0.45f, 0.5f, 0.5f, 1.0f};
    static constexpr int music_row = 2;
    static constexpr int font_row = 3;

    /// The .sf2 ids found when the screen opened.
    std::vector<std::string> fonts_;
};

}  // namespace skynet::menu
