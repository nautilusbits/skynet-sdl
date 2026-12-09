#pragma once

// Port of SkyNet.Game/Menu/MouseScreen.cs: MOUSE.IMG, MOUSE SENSITIVITY
// (CONTROLS -> MOUSE) and GAMEPAD (CONTROLS -> GAMEPAD), the port's own screen
// in the DISPLAY screen's make.

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ui/menu/display_screen.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// MOUSE.IMG: HORIZONTAL and VERTICAL bars of 11 segments, REVERSE VERTICAL
/// and EXIT. A bar keeps DOS's divisor (12 - the segments lit, 3 at first, 9
/// lit), the slower ones light a part of the first segment; left / right steps
/// a bar, a click sets it, Accept steps it on (wrapping). Every change applies to the look at once and is saved.
class MouseScreen final : public PanelScreen {
public:
    MouseScreen();

    std::string name() const override { return "mouse"; }
    void opened() override;

    /// The bar's step for a click at `t` (0..1) across its well: each pixel of
    /// the first segment is one.
    static int lit_at(float t);

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void bar(std::string id, const retroeng::render::Rect& well,
             std::function<int()> get, std::function<void(int)> put);
    void set(const std::function<void()>& change);
    /// The art has every segment lit: the ones past `lit` are covered with
    /// the well, so is the rest of the first one at a slower step.
    void segments(MenuPainter& p, int row, int lit);
};

/// GAMEPAD (DOS's JOYSTICK): LOOK HORIZONTAL and LOOK VERTICAL, INVERT Y,
/// DEADZONE, VIBRATION, BUTTONS and the connected pad's name. Every row applies
/// and saves at once.
class GamepadScreen final : public PanelScreen {
public:
    static constexpr LayoutSize panel_size = DisplayScreen::panel_size;
    static constexpr retroeng::render::Rect name_rect{
        0, DisplayScreen::row_top + 6 * DisplayScreen::row_pitch + 4,
        panel_size.width, 10};
    static constexpr retroeng::render::Rect exit_rect =
        DisplayScreen::exit_rect;
    static constexpr std::string_view no_pad = "NO GAMEPAD CONNECTED";

    struct Row {
        std::string_view id;
        std::string_view label;
    };
    static constexpr std::array<Row, 6> rows{{
        {"padh", "LOOK HORIZONTAL"},
        {"padv", "LOOK VERTICAL"},
        {"invert", "INVERT Y"},
        {"deadzone", "DEADZONE"},
        {"vibration", "VIBRATION"},
        {"buttons", "BUTTONS"},
    }};

    GamepadScreen();

    std::string name() const override { return "gamepad"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

    /// The text of a row's value box.
    std::string value(std::string_view id) const;

    /// The line under the rows: the pad plugged in, or no_pad.
    std::string pad_line() const;

    /// A bar row's value, minimum and maximum; nullopt for the other rows.
    std::optional<std::array<int, 3>> bar(std::string_view id) const;

private:
    /// A bar row: left / right by a step, Accept on by a step (wrapping), a
    /// click sets it.
    void slider(int i, std::function<int()> get, std::function<void(int)> put,
                int min, int max, int step);
    void toggle(int i, const std::function<void()>& flip);
    void live(const std::function<void()>& change);
};

}  // namespace skynet::menu
