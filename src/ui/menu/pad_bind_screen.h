#pragma once

// Port of SkyNet.Game/Menu/PadBindScreen.cs: GAMEPAD BUTTONS (CONTROLS ->
// GAMEPAD -> BUTTONS), every action with its gamepad buttons in a scrolling
// list a gamepad alone can work.

#include <string>
#include <string_view>
#include <vector>

#include "retroeng/platform/bindings.h"

#include "ui/menu/list_scroll.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// GAMEPAD BUTTONS: MOVE and LOOK (Accept swaps the sticks), the actions,
/// MENU (START, fixed). Left or Delete clears a row; while a row waits, Start
/// or Esc cancels. DEFAULT puts the gamepad's defaults back.
class PadBindScreen final : public PanelScreen {
public:
    /// GAMEPAD's row to here.
    static constexpr std::string_view caption = "BUTTONS";

    static constexpr LayoutSize panel_size{280, 194};
    static constexpr int visible_rows = 11;
    static constexpr int row_top = 21;
    static constexpr int row_pitch = 12;
    static constexpr retroeng::render::Rect value_box{146, 0, 126, 10};
    static constexpr retroeng::render::Rect hint_rect{
        6, row_top + visible_rows * row_pitch + 4, panel_size.width - 12, 12};
    static constexpr retroeng::render::Rect default_rect{6, 175, 90, 18};
    static constexpr retroeng::render::Rect exit_rect{
        panel_size.width - MenuLayout::options_exit.width, 175,
        MenuLayout::options_exit.width, MenuLayout::options_exit.height};

    static constexpr std::string_view unbound = "---";
    static constexpr std::string_view waiting = "PRESS A BUTTON";
    static constexpr std::string_view hint = "A: REBIND   LEFT: CLEAR";
    static constexpr std::string_view wait_hint = "START: CANCEL";

    /// What a row is: the stick choice, an action to bind, or the fixed menu
    /// button.
    enum class RowKind { Move, Look, Action, Fixed };

    struct Row {
        RowKind kind = RowKind::Action;
        std::string label;
        int action = -1;
    };

    PadBindScreen();

    std::string name() const override { return "padbind"; }
    void opened() override;
    bool intercept(const MenuInput& input) override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// The list: MOVE and LOOK, the leading actions, the others, the fixed
    /// ones last.
    static std::vector<Row> make_rows(retroeng::platform::Bindings* bindings);

    const std::vector<Row>& rows() const { return rows_; }
    /// The first row shown.
    int top() const { return top_; }
    /// The row Accept, Left act on.
    int selected() const { return selected_; }
    /// The row waiting for a button, -1 when none.
    int capturing() const { return capturing_; }

    /// The text of a row's value box.
    std::string value(int row) const;

    /// Selects `row`, scrolling so a row stays in view on either side of it.
    void select(int row);

    static retroeng::render::Rect row_rect(int i) {
        return retroeng::render::Rect{4, row_top + i * row_pitch - 1,
                                      panel_size.width - 8, row_pitch - 1};
    }

private:
    retroeng::platform::Bindings* bindings() const;
    void pick(int row);
    /// Left / Delete on an action row: no button for it.
    void clear(int row);
    void reset_defaults();
    void save(retroeng::platform::Bindings& b);
    static int slot(const MenuItem* item);
    void capture(const MenuInput& input);
    /// Small marks at the list's right edge when rows lie above or below it.
    void draw_scroll_marks(MenuPainter& p);

    std::vector<Row> rows_;
    ListScroll scroll_{visible_rows, row_pitch};
    int top_ = 0;
    int selected_ = 0;
    int capturing_ = -1;
    bool armed_ = false;
};

}  // namespace skynet::menu
