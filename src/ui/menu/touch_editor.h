#pragma once

// Port of SkyNet.Game/Menu/TouchEditor.cs: editing where the on-screen
// controls are (CONTROLS -> TOUCH LAYOUT). A control is dragged by any part
// of it (past drag_start, so a tap only selects), SMALLER / BIGGER resize the
// selected control (the stick and the pause button too), RESET brings the
// selected control's default back (again, or with none selected: every
// default), SAVE keeps the edits, CANCEL drops them. A tap off the controls
// keeps the selection. No control overlaps the pause button: a moved control
// is pushed out of it, a move that still overlaps is refused. The tools' row
// stands at the top, at the bottom while the selected control is in the top
// half. Controls stay in the TouchRoom (above the HUD panel). Any unit (the
// menu's canvas): measure() gives the room in it.
//
//    [RESET]     [SMALLER] [BIGGER] [CANCEL] [SAVE]
//   + MOVE +                                  [||]
//   |      |                     [WPN-] [WPN+]
//   +------+                     [ALT ] [USE ]
//                                [JUMP] [FIRE]

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "ui/hud/touch_layout.h"

namespace skynet::menu {

class TouchEditor {
public:
    enum class Tool { Reset, Smaller, Bigger, Cancel, Save };

    enum class Outcome { Editing, Saved, Cancelled };

    /// An engine button: its label and grid place.
    struct Button {
        std::string label;
        int column = 0;
        int row = 0;
    };

    struct ToolArea {
        Tool tool = Tool::Reset;
        retroeng::render::RectF area;
    };

    TouchEditor(std::map<std::string, std::string> saved,
                std::vector<Button> buttons);

    /// The edited places.
    hud::TouchLayout& layout() { return layout_; }
    const hud::TouchLayout& layout() const { return layout_; }

    /// The controls, hit in this order (the stick under the buttons and
    /// pause).
    std::vector<std::string> ids() const;

    const std::optional<std::string>& selected() const { return selected_; }

    const std::vector<ToolArea>& tools() const { return tools_; }

    /// The places differ from the saved ones.
    bool changed() const;

    /// Where controls may stand (the screen, a button's side, the panel).
    void measure(const hud::TouchRoom& room);

    /// A control's square (the stick: its full push).
    retroeng::render::RectF area_of(const std::string& id) const;

    /// A finger lands: a tool, else a control (selected and grabbed);
    /// elsewhere the selection stays.
    Outcome press(const retroeng::Vec2& at);

    /// The finger moves: past the drag start, the grabbed control follows;
    /// the row gives way.
    void drag(const retroeng::Vec2& at);

    void release() { grip_ = Grip::None; }

    /// The next (+1) or previous (-1) control (keys, a gamepad).
    void select(int step);

    Outcome use(Tool tool);

    /// The selected control grows (+1) or shrinks (-1) about its centre (a
    /// floating stick stays floating).
    void grow(int step);

    /// A tool's caption ("RESET").
    static std::string caption(Tool tool);

private:
    enum class Edge { Top, Bottom };

    /// A finger on a control: down (a tap so far), or moving it.
    enum class Grip { None, Down, Moving };

    retroeng::render::RectF area(const std::string& id,
                                 const hud::TouchSpot& spot) const;
    void reset();
    void place(const std::string& id, const retroeng::Vec2& centre,
               float size);
    retroeng::Vec2 off_pause(const std::string& id,
                             const hud::TouchSpot& spot) const;
    bool on_pause(const std::string& id, const hud::TouchSpot& spot) const;
    hud::TouchSpot spot_of(const std::string& id) const;
    hud::TouchSpot grid(const std::string& id) const;
    void lay_tools();

    std::map<std::string, std::string> saved_;
    std::vector<Button> buttons_;
    hud::TouchLayout layout_;
    std::vector<ToolArea> tools_;
    std::optional<std::string> selected_;
    hud::TouchRoom room_;
    Edge edge_ = Edge::Top;
    Grip grip_ = Grip::None;
    retroeng::Vec2 grab_;
    retroeng::Vec2 down_;
};

}  // namespace skynet::menu
