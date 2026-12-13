// Port of SkyNet.Game/Menu/MouseScreen.cs.

#include "ui/menu/mouse_screen.h"

#include <algorithm>
#include <cmath>

#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/pad_bind_screen.h"

namespace skynet::menu {

namespace {

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::string percent(int value) { return std::to_string(value) + "%"; }

}  // namespace

// --- MouseScreen -----------------------------------------------------------

MouseScreen::MouseScreen()
    : PanelScreen(std::string(MenuLayout::mouse_image), MenuLayout::mouse_size,
                  MenuLayout::mouse_scale) {}

void MouseScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    bar("horizontal", MenuLayout::mouse_horizontal, [&s] { return s.mouse_h; },
        [&s](int value) { s.mouse_h = value; });
    bar("vertical", MenuLayout::mouse_vertical, [&s] { return s.mouse_v; },
        [&s](int value) { s.mouse_v = value; });

    {
        MenuItem& item = add(MenuItem("reverse", at(MenuLayout::mouse_reverse)));
        item.lit = lit(std::string(MenuLayout::mouse_lit),
                       MenuLayout::mouse_lit_at, 0);
        item.activate = [this, &s] {
            set([&s] { s.mouse_invert_y = !s.mouse_invert_y; });
        };
    }
    {
        MenuItem& item = add(MenuItem("exit", at(MenuLayout::mouse_exit)));
        item.lit = lit(std::string(MenuLayout::mouse_lit),
                       MenuLayout::mouse_lit_at, 1);
        item.activate = [this] { menu().pop(); };
    }
    highlight = 0;
}

int MouseScreen::lit_at(float t) {
    const float x = static_cast<float>(MenuLayout::mouse_horizontal.x) +
                    t * static_cast<float>(MenuLayout::mouse_horizontal.width);
    const float along = x - static_cast<float>(MenuLayout::mouse_segment_x);
    if (along < static_cast<float>(MenuLayout::mouse_segment_width)) {
        const int part = static_cast<int>(std::floor(along)) + 1;
        return std::max(part + 1 - MenuLayout::mouse_segment_width,
                        settings::MenuSettings::mouse_min_lit);
    }

    const int lit = static_cast<int>(std::floor(
                        along /
                        static_cast<float>(MenuLayout::mouse_segment_pitch))) +
                    1;
    return std::clamp(lit, 1, settings::MenuSettings::mouse_steps);
}

void MouseScreen::bar(std::string id, const retroeng::render::Rect& well,
                      std::function<int()> get,
                      std::function<void(int)> put) {
    MenuItem& item = add(MenuItem(std::move(id), at(well)));
    item.adjust = [this, get, put](int d) {
        const int lit = settings::MenuSettings::mouse_lit(get()) + d;
        set([put, lit] { put(settings::MenuSettings::mouse_value(lit)); });
    };
    item.activate = [this, get, put] {
        const int lit = settings::MenuSettings::mouse_lit(get());
        const int next =
            lit >= settings::MenuSettings::mouse_steps ? settings::MenuSettings::mouse_min_lit
                                             : lit + 1;
        set([put, next] { put(settings::MenuSettings::mouse_value(next)); });
    };
    item.click_at = [this, put](float t) {
        const int lit = lit_at(t);
        set([put, lit] { put(settings::MenuSettings::mouse_value(lit)); });
    };
}

void MouseScreen::set(const std::function<void()>& change) {
    change();
    menu().changed();
}

void MouseScreen::segments(MenuPainter& p, int row, int lit) {
    // A slower step (0, -1, ..) keeps all but 1, 2, .. pixels of the first
    // segment.
    const int part = lit < 1 ? MenuLayout::mouse_segment_width + lit - 1 : 0;
    for (int i = std::max(lit, 0); i < settings::MenuSettings::mouse_steps; ++i) {
        const int skip = i == 0 ? part : 0;
        const int x = MenuLayout::mouse_segment_x +
                      i * MenuLayout::mouse_segment_pitch + skip;
        const int w = i == settings::MenuSettings::mouse_steps - 1
                          ? MenuLayout::mouse_segment_width + 1
                          : MenuLayout::mouse_segment_width - skip;
        const retroeng::render::Rect segment = at(retroeng::render::Rect{
            x,
            MenuLayout::mouse_segment_y[static_cast<std::size_t>(row)], w,
            MenuLayout::mouse_segment_height});
        if (!p.image_part(MenuLayout::mouse_image, MenuLayout::menu_palette,
                          MenuLayout::mouse_segment_gap, segment)) {
            p.fill(segment, DosDialog::dark);
        }
    }
}

void MouseScreen::draw_contents(MenuPainter& p) {
    const settings::MenuSettings& s = menu().settings();
    segments(p, 0, settings::MenuSettings::mouse_lit(s.mouse_h));
    segments(p, 1, settings::MenuSettings::mouse_lit(s.mouse_v));
    if (s.mouse_invert_y) {
        if (MenuItem* item = find("reverse")) {
            p.mark(*item, lit(std::string(MenuLayout::mouse_lit),
                              MenuLayout::mouse_lit_at, 0));
        }
    }
}

// --- GamepadScreen ---------------------------------------------------------

GamepadScreen::GamepadScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

void GamepadScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    slider(0, [&s] { return s.pad_h; }, [&s](int value) { s.pad_h = value; },
           settings::MenuSettings::min_pad_look, settings::MenuSettings::max_pad_look,
           settings::MenuSettings::pad_look_step);
    slider(1, [&s] { return s.pad_v; }, [&s](int value) { s.pad_v = value; },
           settings::MenuSettings::min_pad_look, settings::MenuSettings::max_pad_look,
           settings::MenuSettings::pad_look_step);
    toggle(2, [&s] { s.pad_invert_y = !s.pad_invert_y; });
    slider(3, [&s] { return s.pad_dead_zone; },
           [&s](int value) { s.pad_dead_zone = value; },
           settings::MenuSettings::min_pad_dead_zone,
           settings::MenuSettings::max_pad_dead_zone,
           settings::MenuSettings::pad_dead_zone_step);
    toggle(4, [this, &s] {
        s.pad_vibration = !s.pad_vibration;
        if (s.pad_vibration && menu().context().rumble) {
            menu().context().rumble(0.5f, 0.5f, 250);
        }
    });

    {
        MenuItem& item = add(MenuItem(
            std::string(rows[5].id), at(DisplayScreen::row_rect(5))));
        item.activate = [this] { menu().push(new PadBindScreen()); };
    }
    {
        MenuItem& item = add(MenuItem("exit", at(exit_rect)));
        item.lit = lit(std::string(MenuLayout::options_lit),
                       LayoutPoint{exit_rect.x - MenuLayout::options_exit.x +
                                       MenuLayout::options_lit_at.x,
                                   exit_rect.y - MenuLayout::options_exit.y +
                                       MenuLayout::options_lit_at.y},
                       11);
        item.activate = [this] { menu().pop(); };
    }
    highlight = 0;
}

void GamepadScreen::slider(int i, std::function<int()> get,
                           std::function<void(int)> put, int min, int max,
                           int step) {
    const retroeng::render::Rect box = DisplayScreen::value_box(i);
    const retroeng::render::Rect row = DisplayScreen::row_rect(i);
    MenuItem& item =
        add(MenuItem(std::string(rows[static_cast<std::size_t>(i)].id),
                     at(row)));
    item.adjust = [this, get, put, min, max, step](int d) {
        live([get, put, min, max, step, d] {
            put(std::clamp(get() + d * step, min, max));
        });
    };
    item.activate = [this, get, put, min, max, step] {
        live([get, put, min, max, step] {
            put(get() >= max ? min : std::min(max, get() + step));
        });
    };
    item.click_at = [this, put, box, row, min, max, step](float t) {
        const float x = static_cast<float>(row.x) +
                        t * static_cast<float>(row.width);
        const float f = std::clamp(
            (x - static_cast<float>(box.x)) /
                static_cast<float>(box.width),
            0.0f, 1.0f);
        live([put, f, min, max, step] {
            put(min + static_cast<int>(std::lround(
                          f * static_cast<float>(max - min) /
                          static_cast<float>(step))) *
                          step);
        });
    };
}

void GamepadScreen::toggle(int i, const std::function<void()>& flip) {
    MenuItem& item =
        add(MenuItem(std::string(rows[static_cast<std::size_t>(i)].id),
                     at(DisplayScreen::row_rect(i))));
    item.adjust = [this, flip](int) { live(flip); };
    item.activate = [this, flip] { live(flip); };
}

void GamepadScreen::live(const std::function<void()>& change) {
    change();
    menu().changed();
}

std::optional<std::array<int, 3>> GamepadScreen::bar(
    std::string_view id) const {
    const settings::MenuSettings& s = menu().settings();
    if (id == "padh") {
        return std::array<int, 3>{s.pad_h, settings::MenuSettings::min_pad_look,
                                  settings::MenuSettings::max_pad_look};
    }
    if (id == "padv") {
        return std::array<int, 3>{s.pad_v, settings::MenuSettings::min_pad_look,
                                  settings::MenuSettings::max_pad_look};
    }
    if (id == "deadzone") {
        return std::array<int, 3>{s.pad_dead_zone,
                                  settings::MenuSettings::min_pad_dead_zone,
                                  settings::MenuSettings::max_pad_dead_zone};
    }
    return std::nullopt;
}

std::string GamepadScreen::value(std::string_view id) const {
    const settings::MenuSettings& s = menu().settings();
    if (id == "padh") {
        return percent(s.pad_h);
    }
    if (id == "padv") {
        return percent(s.pad_v);
    }
    if (id == "invert") {
        return s.pad_invert_y ? "ON" : "OFF";
    }
    if (id == "deadzone") {
        return percent(s.pad_dead_zone);
    }
    if (id == "vibration") {
        return s.pad_vibration ? "ON" : "OFF";
    }
    if (id == "buttons") {
        return "EDIT...";
    }
    return {};
}

std::string GamepadScreen::pad_line() const {
    if (menu().context().gamepad_name) {
        const std::optional<std::string> name = menu().context().gamepad_name();
        if (name && !name->empty()) {
            return upper(*name);
        }
    }
    return std::string(no_pad);
}

void GamepadScreen::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, "GAMEPAD",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Row& row = rows[static_cast<std::size_t>(i)];
        const retroeng::render::Rect box =
            at(DisplayScreen::value_box(i));
        p.text(DosDialog::font, row.label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f, MenuPainter::text_pale);
        DosDialog::box(p, box);
        if (std::optional<std::array<int, 3>> range = bar(row.id)) {
            const int value_now = (*range)[0];
            const int min = (*range)[1];
            const int max = (*range)[2];
            const int w = (box.width - 2) *
                          (std::clamp(value_now, min, max) - min) / (max - min);
            p.fill(retroeng::render::Rect{box.x + 1, box.y + 1, w,
                                          box.height - 2},
                   retroeng::Vec4{0.35f, 0.85f, 0.45f, 0.85f});
            p.text_in(DosDialog::font, value(row.id), box,
                      MenuPainter::text_pale);
            continue;
        }

        p.text_in(DosDialog::font, value(row.id), box, MenuPainter::text_green);
    }

    const std::string line = pad_line();
    p.text_in(DosDialog::font, line, at(name_rect),
              std::string_view(line) == no_pad ? DosDialog::pending
                                               : MenuPainter::text_green,
              hud::TextOrigin::utf8);
    if (!p.image_part(MenuLayout::options_image, MenuLayout::menu_palette,
                      MenuLayout::options_exit, at(exit_rect))) {
        DosDialog::button(p, at(exit_rect), "EXIT");
    }

    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

}  // namespace skynet::menu
