#pragma once

// Port of SkyNet.Game/Menu/StereoScreen.cs: 3D VIEW (OPTIONS -> DISPLAY ->
// 3D VIEW), the stereo output and the phone viewer, in the DISPLAY screen's
// make.

#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "ui/menu/display_screen.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// MODE, SEPARATION, DEPTH, CANVAS DEPTH, VIEWER, HUD SIZE (the HUD's and
/// menus' share of a viewer's eye), HUD HEIGHT (how far above the eye's centre
/// they sit), HEAD TRACKING, AIM and BACKLIGHT. Every row applies at once (also in game) and is saved.
class StereoScreen final : public PanelScreen {
public:
    /// The DISPLAY screen's row to here.
    static constexpr std::string_view caption = "3D VIEW";
    static constexpr LayoutSize panel_size = DisplayScreen::panel_size;
    static constexpr int row_top = DisplayScreen::row_top;
    static constexpr int row_pitch = DisplayScreen::row_pitch;
    static constexpr retroeng::render::Rect exit_rect =
        DisplayScreen::exit_rect;
    static constexpr retroeng::render::Rect box_at = DisplayScreen::box_at;

    /// The row ids, top to bottom, and their labels.
    struct Row {
        std::string_view id;
        std::string_view label;
    };
    static constexpr std::array<Row, 10> rows{{
        {"mode", "MODE"},
        {"separation", "SEPARATION"},
        {"depth", "DEPTH"},
        {"canvas", "CANVAS DEPTH"},
        {"viewer", "VIEWER"},
        {"hudsize", "HUD SIZE"},
        {"hudlift", "HUD HEIGHT"},
        {"head", "HEAD TRACKING"},
        {"aim", "AIM"},
        {"brightness", "BACKLIGHT"},
    }};

    StereoScreen();

    std::string name() const override { return "3dview"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

    /// The text of a row's value box.
    std::string value(std::string_view id) const;

    static retroeng::render::Rect value_box(int i) {
        return retroeng::render::Rect{box_at.x, row_top + i * row_pitch,
                                      box_at.width, box_at.height};
    }

    static retroeng::render::Rect row_rect(int i) {
        return retroeng::render::Rect{4, row_top + i * row_pitch - 1,
                                      panel_size.width - 8, row_pitch - 1};
    }

private:
    void add_row(int i, std::function<void(int)> step);
};

}  // namespace skynet::menu
