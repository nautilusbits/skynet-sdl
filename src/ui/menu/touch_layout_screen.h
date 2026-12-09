#pragma once

// Port of SkyNet.Game/Menu/TouchLayoutScreen.cs: TOUCH LAYOUT (CONTROLS ->
// TOUCH LAYOUT, a touch screen only): the on-screen controls over the dimmed
// screen, edited by TouchEditor. A finger (the mouse) drags; keys: Up / Down
// pick a control, Left / Right shrink or grow it, Enter saves, Back cancels.
// Saved places go to the settings and the controls take them at once.

#include <memory>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/touch_editor.h"

namespace skynet::menu {

class TouchLayoutScreen final : public MenuScreen {
public:
    static constexpr std::string_view id = "touchlayout";
    static constexpr std::string_view caption = "TOUCH LAYOUT";

    std::string name() const override { return std::string(id); }
    void opened() override;
    /// Every input is the editor's.
    bool intercept(const MenuInput& input) override;
    void draw(MenuPainter& painter) override;

    /// The editor, null until opened on a touch screen.
    const TouchEditor* editor() const { return editor_.get(); }

private:
    void finish(TouchEditor::Outcome outcome);

    std::unique_ptr<TouchEditor> editor_;
    retroeng::Vec2 pointer_;
};

}  // namespace skynet::menu
