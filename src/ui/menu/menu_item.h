#pragma once

// The data half of SkyNet.Game/Menu/MenuSystem.cs: a frame of DOS's lit-button
// art and a baked button of a menu image. (The screens and the system itself
// arrive with the rest of the Menu module.)

#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "ui/menu/menu_layout.h"

namespace skynet::menu {

using retroeng::render::Rect;

/// A frame of DOS's lit-button art (a .CFA such as MAIN1BTN.CFA) and its
/// top-left in DOS pixels: what DOS draws over a button when it is the chosen
/// one.
struct LitArt {
    std::string art;
    int frame = 0;
    LayoutPoint at;
};

/// A baked button of a menu image: its DOS rectangle on the 320 x 200 screen
/// and what it does.
class MenuItem {
public:
    MenuItem() = default;
    MenuItem(std::string id, Rect rect)
        : rect(rect), id_(std::move(id)) {}

    const std::string& id() const { return id_; }

    Rect rect;
    bool enabled = true;

    /// DOS's lit frame of the button; none: a soft highlight over rect.
    std::optional<LitArt> lit;

    /// Accept or a click.
    std::function<void()> activate;

    /// Left / right on the item (sliders, LOW / MED / HIGH rows); empty:
    /// left / right move the highlight.
    std::function<void(int)> adjust;

    /// A click at a fraction 0..1 across the item (sliders).
    std::function<void(float)> click_at;

    bool contains(const retroeng::Vec2& dos) const {
        return dos.x >= static_cast<float>(rect.left()) &&
               dos.x < static_cast<float>(rect.right()) &&
               dos.y >= static_cast<float>(rect.top()) &&
               dos.y < static_cast<float>(rect.bottom());
    }

    retroeng::Vec2 centre() const {
        return retroeng::Vec2{static_cast<float>(rect.x) +
                                  static_cast<float>(rect.width) * 0.5f,
                              static_cast<float>(rect.y) +
                                  static_cast<float>(rect.height) * 0.5f};
    }

private:
    std::string id_;
};

}  // namespace skynet::menu
