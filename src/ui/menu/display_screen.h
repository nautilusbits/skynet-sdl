#pragma once

// Port of SkyNet.Game/Menu/DisplayScreen.cs: DISPLAY (OPTIONS -> DISPLAY), the
// port's own screen composed from OPTIONS.IMG's stone, wells and EXIT, and
// KEEP THESE SETTINGS? after APPLY.

#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "ui/menu/display_modes.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// DISPLAY: WINDOW and RESOLUTION (applied with APPLY, then KEEP THESE
/// SETTINGS?), VSYNC, RENDER SCALE, BRIGHTNESS, LOOK, RENDERER, ASCII COLOUR,
/// FPS COUNTER, HUD STYLE, HUD ART, CROSSHAIR, UI SCALE and 3D VIEW. ENHANCED... opens
/// the enhanced look's options.
class DisplayScreen final : public PanelScreen {
public:
    static constexpr LayoutSize panel_size{224, 216};
    static constexpr int row_top = 22;
    static constexpr int row_pitch = 12;
    static constexpr retroeng::render::Rect box_at{104, 0, 110, 10};
    /// The buttons' row, under the fourteen rows.
    static constexpr int button_top = 198;
    static constexpr retroeng::render::Rect apply_rect{0, button_top, 70, 18};
    /// ENHANCED...: the ENHANCED OPTIONS screen, between APPLY and EXIT.
    static constexpr retroeng::render::Rect enhanced_rect{74, button_top, 103, 18};
    /// EXIT, cut from OPTIONS.IMG with its lit frame (OPTBTN.CFA 11).
    static constexpr retroeng::render::Rect exit_rect{
        panel_size.width - MenuLayout::options_exit.width, button_top,
        MenuLayout::options_exit.width, MenuLayout::options_exit.height};

    /// The row ids, top to bottom, and their labels.
    struct Row {
        std::string_view id;
        std::string_view label;
    };
    static constexpr std::array<Row, 14> rows{{
        {"mode", "WINDOW"},
        {"size", "RESOLUTION"},
        {"vsync", "VSYNC"},
        {"scale", "RENDER SCALE"},
        {"brightness", "BRIGHTNESS"},
        {"look", "LOOK"},
        {"renderer", "RENDERER"},
        {"ascii", "ASCII COLOUR"},
        {"fps", "FPS COUNTER"},
        {"hud", "HUD STYLE"},
        {"hudart", "HUD ART"},
        {"crosshair", "CROSSHAIR"},
        {"uiscale", "UI SCALE"},
        {"3dview", "3D VIEW"},
    }};

    DisplayScreen();

    std::string name() const override { return "display"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

    /// The window choice on the screen (applied with APPLY).
    const DisplayChoice& pending() const { return pending_; }
    /// The choice differs from what is in use.
    bool dirty() const;
    const DisplayModes& modes() const { return modes_; }

    /// The text of a row's value box.
    std::string value(std::string_view id) const;

    /// APPLY: the window choice is put in use (not saved) and KEEP THESE
    /// SETTINGS? asks.
    void apply();

    static retroeng::render::Rect row_rect(int i) {
        return retroeng::render::Rect{4, row_top + i * row_pitch - 1,
                                      panel_size.width - 8, row_pitch - 1};
    }

    static retroeng::render::Rect value_box(int i) {
        return retroeng::render::Rect{box_at.x, row_top + i * row_pitch,
                                      box_at.width, box_at.height};
    }

private:
    void add_row(int i, std::function<void(int)> step);
    void live(const std::function<void()>& change);

    DisplayModes modes_ = DisplayModes::fallback();
    /// The first row shown; the rest move up into the hidden rows' place.
    int first_ = 0;
    DisplayChoice pending_;
};

/// KEEP THESE SETTINGS? after APPLY on DISPLAY: YES keeps (and saves) the new
/// window; NO, Esc, or `seconds` without an answer put the old one back. Its
/// YES / NO are QUIT.IMG's, lit with QUITBTN.CFA, on a stone box of the
/// DISPLAY screen's make, drawn over that screen.
class KeepBox final : public PanelScreen {
public:
    static constexpr float seconds = 10.0f;
    static constexpr LayoutSize box_size2{150, 56};
    /// QUIT.IMG's YES / NO strip.
    static constexpr retroeng::render::Rect strip{
        0, MenuLayout::box_yes.y, MenuLayout::box_size.width,
        MenuLayout::box_yes.height};
    static constexpr LayoutPoint strip_at{
        (box_size2.width - MenuLayout::box_size.width) / 2,
        box_size2.height - MenuLayout::box_yes.height - 3};

    explicit KeepBox(DisplayChoice previous);

    std::string name() const override { return "keep"; }
    bool shows_below() const override { return true; }

    /// Seconds until the old window comes back.
    float left() const { return left_; }

    void opened() override;
    void tick(float delta) override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// YES: the window stays and is saved.
    void keep();
    /// NO, Esc or the time out: the old window comes back.
    void revert();

private:
    DisplayChoice previous_;
    float left_ = seconds;
};

}  // namespace skynet::menu
