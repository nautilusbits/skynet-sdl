// Port of SkyNet.Game/Menu/MenuInput.cs.

#include "ui/menu/menu_input.h"

#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/input.h"

namespace skynet::menu {

MenuInput MenuInput::from(
    const retroeng::platform::Input& input,
    const std::function<retroeng::Vec2(float, float)>& to_canvas) {
    MenuInput out;
    out.up = input.was_pressed(retroeng::platform::MenuKey::Up);
    out.down = input.was_pressed(retroeng::platform::MenuKey::Down);
    out.left = input.was_pressed(retroeng::platform::MenuKey::Left);
    out.right = input.was_pressed(retroeng::platform::MenuKey::Right);
    out.accept = input.was_pressed(retroeng::platform::MenuKey::Accept);
    out.back = input.was_pressed(retroeng::platform::MenuKey::Back);
    out.click =
        input.was_clicked(retroeng::platform::Pointer::Left);
    if (input.pointer_moved() || out.click) {
        out.pointer = to_canvas(input.pointer_x(), input.pointer_y());
    }
    out.wheel = input.wheel();
    out.typed = input.typed();
    out.erase = input.was_pressed(retroeng::platform::MenuKey::Backspace);
    out.control = input.last_control();
    out.pad_control = input.last_pad_control();
    return out;
}

}  // namespace skynet::menu
