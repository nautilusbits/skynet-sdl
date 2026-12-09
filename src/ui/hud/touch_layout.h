#pragma once

// Port of SkyNet.Game/Hud/TouchLayout.cs: where the on-screen controls are.
// The engine's grid by default, or the player's places (settings
// `touchLayout`, control label -> "anchor x,anchor y,offset x,offset y,size",
// or "size" alone: resized, not placed - a floating stick). A placed control
// keeps its distance to the nearer screen corner in button sides, so it fits
// another screen. The stick floats (where the finger lands) until placed; its
// size is the engine's stick_scale. The pause button is pause_id.
//
//   touchLayout.FIRE = "1,1,-1.2,-2.5,1.3"
//   +------------------------------+
//   |                   -1.2 sides <| from the right
//   |                       (FIRE) |
//   |                  -2.5 sides ^| from the bottom
//   +------------------------------+

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "retroeng/platform/action_set.h"
#include "gameplay/hud/hud_layout.h"

namespace retroeng::platform {
class TouchControls;
}

namespace skynet::hud {

/// A placed on-screen control: the engine's TouchPlace (a screen point moved
/// by button sides) and its size in buttons (TouchSlot::size).
struct TouchSpot {
    retroeng::platform::TouchPlace place;
    float size = 1.0f;

    bool operator==(const TouchSpot& o) const {
        return place == o.place && size == o.size;
    }
    bool operator!=(const TouchSpot& o) const { return !(*this == o); }
};

/// Where controls may stand (one unit: pixels or the menu's canvas): the
/// screen, a button's side and the HUD panel's top (`floor`; the screen's
/// height with no panel).
struct TouchRoom {
    retroeng::Vec2 screen;
    float side = 0.0f;
    float floor = 0.0f;

    bool operator==(const TouchRoom& o) const {
        return screen == o.screen && side == o.side && floor == o.floor;
    }
    bool operator!=(const TouchRoom& o) const { return !(*this == o); }
};

class TouchLayout {
public:
    /// The stick's id (it has no action).
    static constexpr std::string_view stick_id = "MOVE";
    /// The engine's pause button's id (its action is the menu).
    static constexpr std::string_view pause_id = "PAUSE";

    /// A placed control's size in buttons.
    static constexpr float min_size = 0.6f;
    static constexpr float max_size = 2.0f;

    explicit TouchLayout(const std::map<std::string, std::string>& saved);

    /// The engine's default grid place: columns from the right edge, rows up
    /// from the radar's room.
    static TouchSpot grid(int column, int row);
    /// Where the engine draws a floating stick while no finger walks.
    static TouchSpot stick_default();
    /// The engine's pause button when not placed: the grid's top-right square.
    static TouchSpot pause_default();

    /// The placed stick (the engine's fixed_stick), none: floating.
    std::optional<retroeng::platform::TouchPlace> stick() const;

    /// The places on the engine's controls at once: the buttons (by label),
    /// the stick (fixed when placed, its scale) and the pause button (no
    /// place: the top right). `touch` may be null (buttons only).
    void apply(retroeng::platform::ActionSet& actions,
               retroeng::platform::TouchControls* touch) const;

    /// A control's spot: placed, or the fallback at its size.
    TouchSpot spot_of(std::string_view id, const TouchSpot& fallback) const;

    void set(std::string_view id, const TouchSpot& spot);
    /// An unplaced control's size (a floating stick stays floating).
    void resize(std::string_view id, float size);
    /// Every control back to its default.
    void reset();
    /// One control back to its default; false when it was there already.
    bool reset(std::string_view id);

    /// The room on a screen (pixels): above the HUD panel of `style`.
    static TouchRoom room(const retroeng::platform::TouchControls& touch,
                          const retroeng::Vec2& screen, HudStyle style);

    /// The placed controls kept in a room (a hand-edited file may put them
    /// off it).
    void fit(const TouchRoom& room);

    /// The engine's button, at its place (the grid's when not moved).
    retroeng::platform::TouchSlot slot(int action, const std::string& label,
                                       int column, int row) const;

    /// The placed controls as the settings keep them.
    std::map<std::string, std::string> save() const;

    /// A spot's centre on a screen (pixels, or any unit the side is in).
    static retroeng::Vec2 centre(const TouchSpot& spot,
                                 const retroeng::Vec2& screen, float side);

    /// A control's half extent in button sides (the stick: its full push).
    static float reach(std::string_view id, float size);

    /// The spot of a centre: its size kept in range, the control kept in the
    /// room (on the screen, above the HUD panel), its place from the nearer
    /// corner.
    static TouchSpot spot_at(std::string_view id, const retroeng::Vec2& centre,
                             float size, const TouchRoom& room);

private:
    std::map<std::string, TouchSpot, std::less<>> spots_;
    /// Controls resized but not placed.
    std::map<std::string, float, std::less<>> sizes_;
};

}  // namespace skynet::hud
