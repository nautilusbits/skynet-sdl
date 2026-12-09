// Port of SkyNet.Game/Menu/TouchLayoutScreen.cs.

#include "ui/menu/touch_layout_screen.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "retroeng/platform/action_set.h"
#include "retroeng/platform/touch_controls.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "ui/hud/touch_layout.h"
#include "ui/hud/touch_view.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_painter.h"

namespace skynet::menu {

namespace {

using hud::TouchLayout;
using hud::TouchView;
using retroeng::Vec2;
using retroeng::render::BitmapFont;
using retroeng::render::RectF;
using retroeng::render::Renderer;

constexpr std::string_view help =
    "DRAG TO MOVE - SELECT, THEN SMALLER / BIGGER - RESET: SELECTED, AGAIN: "
    "ALL";
/// The stick's caption once placed (it no longer floats to the finger).
constexpr std::string_view fixed_stick = "MOVE (FIXED)";
constexpr std::string_view saved_note = "TOUCH LAYOUT SAVED";
/// The play HUD's font (the buttons' words).
constexpr std::string_view button_font = "FONT0000.FNT";

constexpr retroeng::Vec4 dim{0.0f, 0.0f, 0.0f, 0.6f};

void word(Renderer& r, BitmapFont* font, std::string_view text, const Vec2& at,
          float pixel) {
    if (font != nullptr) {
        retroeng::render::text_batcher::draw(
            r, *font, text, at, pixel, MenuPainter::text_green,
            retroeng::render::TextAlign::centre);
    }
}

TouchEditor::Outcome keys(TouchEditor& editor, const MenuInput& input) {
    if (input.up || input.down) {
        editor.select(input.down ? 1 : -1);
    }

    if (input.left || input.right) {
        editor.grow(input.right ? 1 : -1);
    }

    if (input.back) {
        return TouchEditor::Outcome::Cancelled;
    }
    return input.accept ? TouchEditor::Outcome::Saved
                        : TouchEditor::Outcome::Editing;
}

}  // namespace

void TouchLayoutScreen::opened() {
    if (editor_) {
        return;
    }

    const std::optional<TouchContext> touch = menu().context().touch();
    if (!touch || touch->controls == nullptr || touch->actions == nullptr) {
        return;
    }

    std::vector<TouchEditor::Button> buttons;
    for (const retroeng::platform::TouchSlot& s : touch->actions->touch()) {
        buttons.push_back(TouchEditor::Button{s.label, s.column, s.row});
    }
    editor_ = std::make_unique<TouchEditor>(menu().settings().touch_layout,
                                            std::move(buttons));
}

bool TouchLayoutScreen::intercept(const MenuInput& input) {
    if (!editor_) {
        menu().pop();
        return true;
    }

    TouchEditor::Outcome outcome = keys(*editor_, input);
    pointer_ = input.pointer.value_or(pointer_);
    if (input.click) {
        outcome = editor_->press(pointer_);
    } else if (input.held) {
        editor_->drag(pointer_);
    } else {
        editor_->release();
    }

    finish(outcome);
    return true;
}

void TouchLayoutScreen::finish(TouchEditor::Outcome outcome) {
    if (outcome == TouchEditor::Outcome::Editing || !editor_) {
        return;
    }

    if (outcome == TouchEditor::Outcome::Saved && editor_->changed()) {
        menu().settings().touch_layout = editor_->layout().save();
        menu().changed();
        menu().show_toast(std::string(saved_note));
    }

    menu().pop();
}

void TouchLayoutScreen::draw(MenuPainter& p) {
    const std::optional<TouchContext> touch = menu().context().touch();
    if (!editor_ || !touch || touch->controls == nullptr) {
        return;
    }

    // The editor in canvas units: the window's pixels scaled to the canvas's
    // height.
    retroeng::platform::TouchControls& controls = *touch->controls;
    const Vec2 screen = touch->screen;
    const RectF canvas = p.frame().window();
    const float unit = canvas.height / std::max(screen.y, 1.0f);
    const hud::TouchRoom room =
        TouchLayout::room(controls, screen, menu().settings().hud_style);
    editor_->measure(hud::TouchRoom{Vec2{canvas.width, canvas.height},
                                    room.side * unit, room.floor * unit});

    Renderer& r = p.renderer();
    r.fill_rect(canvas, dim);
    std::optional<BitmapFont>& loaded = p.font(button_font);
    BitmapFont* font = loaded ? &*loaded : nullptr;
    const float line = std::max(1.0f, std::round(2.0f * controls.scale())) * unit;
    const std::vector<std::string> ids = editor_->ids();
    for (auto it = ids.rbegin(); it != ids.rend(); ++it) {
        const std::string& id = *it;
        const RectF area = editor_->area_of(id);
        const TouchView::Shade shade = editor_->selected() == id
                                           ? TouchView::Shade::Selected
                                           : TouchView::Shade::Idle;
        if (id == TouchLayout::stick_id) {
            const Vec2 centre{area.x + area.width / 2.0f,
                              area.y + area.height / 2.0f};
            TouchView::stick(r, centre, centre, area.width / 2.0f, line, shade);
            word(r, font,
                 editor_->layout().stick() ? fixed_stick : TouchLayout::stick_id,
                 centre + Vec2{0.0f, area.height / 2.0f + 2.0f * line}, line);
            continue;
        }

        TouchView::button(r, area,
                          id == TouchLayout::pause_id ? TouchView::pause_label
                                                      : id,
                          shade, font, line, unit);
    }

    // SAVE stands out (the pale ink of a selected control); the rest look
    // pressed.
    for (const TouchEditor::ToolArea& t : editor_->tools()) {
        const TouchView::Shade look = t.tool == TouchEditor::Tool::Save
                                          ? TouchView::Shade::Selected
                                          : TouchView::Shade::Held;
        TouchView::button(r, t.area, TouchEditor::caption(t.tool), look, font,
                          line, unit);
    }

    // The help under the row, or over it at the bottom.
    const std::vector<TouchEditor::ToolArea>& tools = editor_->tools();
    if (tools.empty()) {
        return;
    }
    const RectF& first = tools.front().area;
    const float font_line =
        font != nullptr ? static_cast<float>(font->line_height()) : 0.0f;
    const float below = first.top() < canvas.height / 2.0f
                            ? first.bottom() + 2.0f * line
                            : first.top() - 2.0f * line - font_line * line;
    word(r, font, help, Vec2{canvas.width / 2.0f, below}, line);
}

}  // namespace skynet::menu
