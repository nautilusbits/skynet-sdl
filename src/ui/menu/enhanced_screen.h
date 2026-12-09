#pragma once

// Port of SkyNet.Game/Menu/EnhancedScreen.cs: ENHANCED OPTIONS (DISPLAY ->
// ENHANCED...), the port's own screen in the DISPLAY screen's make.

#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "ui/menu/display_screen.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// SHADOWS, ANTI-ALIASING, LIGHTS, AMBIENT, AMBIENT OCCLUSION, GLOW, SURFACE
/// RELIEF, PARTICLES, TEXTURE FILTER and BLACK SKY. They belong to the ENHANCED look:
/// under ORIGINAL they can be set ahead, greyed, with a line saying so.
class EnhancedScreen final : public PanelScreen {
public:
    static constexpr std::string_view caption = "ENHANCED...";
    static constexpr std::string_view original_note =
        "FOR THE ENHANCED LOOK ONLY";

    static constexpr LayoutSize panel_size = DisplayScreen::panel_size;
    static constexpr int row_top = DisplayScreen::row_top;
    /// A pixel tighter than DISPLAY's: ten rows and the note fit above EXIT.
    static constexpr int row_pitch = DisplayScreen::row_pitch - 1;
    static constexpr retroeng::render::Rect exit_rect =
        DisplayScreen::exit_rect;
    /// The value boxes start further right than DISPLAY's: AMBIENT OCCLUSION
    /// is long.
    static constexpr retroeng::render::Rect box_at{112, 0, 102, 10};
    static constexpr retroeng::render::Rect note_rect{
        0, row_top + 10 * row_pitch - 1, exit_rect.x, 10};

    struct Row {
        std::string_view id;
        std::string_view label;
    };
    static constexpr std::array<Row, 10> rows{{
        {"shadows", "SHADOWS"},
        {"aa", "ANTI-ALIASING"},
        {"lights", "LIGHTS"},
        {"ambient", "AMBIENT"},
        {"occlusion", "AMBIENT OCCLUSION"},
        {"glow", "GLOW"},
        {"relief", "SURFACE RELIEF"},
        {"particles", "PARTICLES"},
        {"filter", "TEXTURE FILTER"},
        {"sky", "BLACK SKY"},
    }};

    EnhancedScreen();

    std::string name() const override { return "enhanced"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

    /// The look is ORIGINAL: the rows are kept for ENHANCED and shown greyed.
    bool for_original() const;

    /// The text of a row's value box.
    std::string value(std::string_view id) const;

    static retroeng::render::Rect value_box(int i) {
        return retroeng::render::Rect{box_at.x, row_top + i * row_pitch,
                                      box_at.width, box_at.height};
    }

    /// A row's clickable strip (DISPLAY's at this screen's pitch).
    static retroeng::render::Rect row_rect(int i) {
        return retroeng::render::Rect{4, row_top + i * row_pitch - 1,
                                      panel_size.width - 8, row_pitch - 1};
    }

private:
    void add_row(int i, std::function<void(int)> step);
    void live(const std::function<void()>& change);
};

}  // namespace skynet::menu
