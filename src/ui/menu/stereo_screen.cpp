// Port of SkyNet.Game/Menu/StereoScreen.cs.

#include "ui/menu/stereo_screen.h"

#include "retroeng/render/screen_brightness.h"

#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/stereo_options.h"

namespace skynet::menu {

using retroeng::render::ScreenBrightnessLevels;

StereoScreen::StereoScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

void StereoScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    add_row(0, [&s](int step) {
        s.stereo = StereoOptions::step_mode(s.stereo, step);
    });
    add_row(1, [&s](int step) {
        s.stereo_separation = StereoOptions::step_separation(
            s.stereo_separation, step);
    });
    add_row(2, [&s](int step) {
        s.stereo_depth = StereoOptions::step_depth(s.stereo_depth, step);
    });
    add_row(3, [&s](int step) {
        s.canvas_depth = StereoOptions::step_canvas_depth(s.canvas_depth, step);
    });
    add_row(4, [&s](int step) {
        s.viewer = StereoOptions::step_viewer(s.viewer, step);
    });
    add_row(5, [&s](int step) {
        s.hud_size = StereoOptions::step_hud_size(s.hud_size, step);
    });
    add_row(6, [&s](int step) {
        s.hud_lift = StereoOptions::step_hud_lift(s.hud_lift, step);
    });
    add_row(7, [&s](int step) {
        s.head_tracking = StereoOptions::step_head(s.head_tracking, step);
    });
    add_row(8, [&s](int step) {
        s.aim = StereoOptions::step_aim(s.aim, step);
    });
    add_row(9, [&s](int step) {
        s.screen_brightness =
            ScreenBrightnessLevels::step(s.screen_brightness, step);
    });

    MenuItem& exit = add(MenuItem("exit", at(exit_rect)));
    exit.lit = lit(std::string(MenuLayout::options_lit),
                   LayoutPoint{exit_rect.x - MenuLayout::options_exit.x +
                                   MenuLayout::options_lit_at.x,
                               exit_rect.y - MenuLayout::options_exit.y +
                                   MenuLayout::options_lit_at.y},
                   11);
    exit.activate = [this] { menu().pop(); };
    highlight = 0;
}

void StereoScreen::add_row(int i, std::function<void(int)> step) {
    MenuItem& item = add(MenuItem(
        std::string(rows[static_cast<std::size_t>(i)].id), at(row_rect(i))));
    item.adjust = [this, step](int d) {
        step(d);
        menu().changed();
    };
    item.activate = [this, step] {
        step(1);
        menu().changed();
    };
}

std::string StereoScreen::value(std::string_view id) const {
    const settings::MenuSettings& s = menu().settings();
    if (id == "mode") {
        return StereoOptions::mode_name(s.stereo);
    }
    if (id == "separation") {
        return std::to_string(s.stereo_separation);
    }
    if (id == "depth") {
        return std::to_string(s.stereo_depth);
    }
    if (id == "canvas") {
        return s.canvas_depth == 0 ? "AT THE SCREEN"
                                   : std::to_string(s.canvas_depth);
    }
    if (id == "viewer") {
        return StereoOptions::viewer_name(s.viewer, s.lens_k1, s.lens_k2);
    }
    if (id == "hudsize") {
        return std::to_string(s.hud_size) + "%";
    }
    if (id == "hudlift") {
        return std::to_string(s.hud_lift) + "%";
    }
    if (id == "head") {
        return s.head_tracking == settings::HeadTracking::Off ? "OFF" : "GYROSCOPE";
    }
    if (id == "aim") {
        return s.aim == settings::AimCoupling::Coupled ? "WITH THE HEAD" : "ON ITS OWN";
    }
    if (id == "brightness") {
        return ScreenBrightnessLevels::name(s.screen_brightness);
    }
    return {};
}

void StereoScreen::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, std::string(caption),
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Row& row = rows[static_cast<std::size_t>(i)];
        const retroeng::render::Rect box = at(value_box(i));
        p.text(DosDialog::font, row.label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f, MenuPainter::text_pale);
        DosDialog::box(p, box);
        p.text_in(DosDialog::font, value(row.id), box, MenuPainter::text_green);
    }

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
