// Port of SkyNet.Game/Menu/DisplayScreen.cs.

#include "ui/menu/display_screen.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "gameplay/hud/hud_layout.h"
#include "core/look.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/enhanced_screen.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/stereo_options.h"
#include "ui/menu/stereo_screen.h"
#include "ui/menu/view_styles.h"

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

std::string percent(int value) {
    std::ostringstream out;
    out << value << '%';
    return out.str();
}

}  // namespace

DisplayScreen::DisplayScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

bool DisplayScreen::dirty() const {
    return pending_ != DisplayChoice::from(menu().settings());
}

void DisplayScreen::opened() {
    MenuContext& context = menu().context();
    modes_ = context.display ? context.display().value_or(DisplayModes::fallback())
                             : DisplayModes::fallback();
    pending_ = DisplayChoice::from(menu().settings());

    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    first_ = context.window == WindowKind::FixedFullscreen ? 2 : 0;
    if (first_ == 0) {
        add_row(0, [this](int step) {
            pending_ = DisplayOptions::step_mode(pending_, step);
        });
        add_row(1, [this](int step) {
            if (pending_.mode == WindowMode::Borderless) {
                menu().show_toast("BORDERLESS TAKES THE DESKTOP'S SIZE");
            }
            pending_ = DisplayOptions::step_size(pending_, modes_, step);
        });
    }

    add_row(2, [this, &s](int step) {
        live([this, &s, step] {
            s.vsync = DisplayOptions::step_vsync(s.vsync, step, modes_.vsync);
        });
    });
    add_row(3, [this, &s](int step) {
        live([&s, step] {
            s.render_scale = DisplayOptions::step_scale(s.render_scale, step);
        });
    });

    {
        const retroeng::render::Rect bar = value_box(4 - first_);
        const retroeng::render::Rect row = row_rect(4 - first_);
        MenuItem& item = add(MenuItem(std::string(rows[4].id), at(row)));
        item.adjust = [this, &s](int step) {
            live([&s, step] {
                s.brightness =
                    DisplayOptions::step_brightness(s.brightness, step);
            });
        };
        item.activate = [this, &s] {
            live([&s] {
                s.brightness = s.brightness >= settings::MenuSettings::max_brightness
                                   ? settings::MenuSettings::min_brightness
                                   : DisplayOptions::step_brightness(
                                         s.brightness, 1);
            });
        };
        item.click_at = [this, &s, bar, row](float t) {
            const float x = static_cast<float>(row.x) +
                            t * static_cast<float>(row.width);
            const float f = std::clamp(
                (x - static_cast<float>(bar.x)) /
                    static_cast<float>(bar.width),
                0.0f, 1.0f);
            const int steps = (settings::MenuSettings::max_brightness -
                               settings::MenuSettings::min_brightness) /
                              settings::MenuSettings::brightness_step;
            live([&s, f] {
                s.brightness =
                    settings::MenuSettings::min_brightness +
                    static_cast<int>(std::lround(f * static_cast<float>(steps))) *
                        settings::MenuSettings::brightness_step;
            });
        };
    }

    add_row(5, [this, &s](int) {
        if (s.look == Look::Original && !menu().context().enhanced_available) {
            menu().show_toast("ENHANCED: COMING SOON");
            return;
        }
        live([&s] {
            s.look = s.look == Look::Original ? Look::Enhanced : Look::Original;
        });
    });
    add_row(6, [this, &s](int step) {
        live([&s, step] { s.style = ViewStyles::step(s.style, step); });
    });
    add_row(7, [this, &s](int step) {
        live([&s, step] {
            s.ascii_colour = ViewStyles::step(s.ascii_colour, step);
        });
    });
    add_row(8, [this, &s](int) {
        live([&s] { s.show_fps = !s.show_fps; });
    });
    add_row(9, [this, &s](int) {
        live([&s] {
            s.hud_style = s.hud_style == hud::HudStyle::Classic
                              ? hud::HudStyle::Modern
                              : hud::HudStyle::Classic;
        });
    });
    add_row(10, [this, &s](int) {
        live([&s] {
            s.hud_art = s.hud_art == HudArtSet::HiRes
                            ? HudArtSet::LowRes
                            : HudArtSet::HiRes;
        });
    });
    add_row(11, [this, &s](int step) {
        live([&s, step] {
            s.crosshair = hud::Crosshairs::step(s.crosshair, step);
        });
    });
    add_row(12, [this, &s](int step) {
        live([&s, step] {
            const int next =
                (static_cast<int>(s.ui_scale) + step + 4) % 4;
            s.ui_scale = static_cast<hud::UiScale>(next);
        });
    });

    {
        MenuItem& view = add(MenuItem(std::string(rows[13].id),
                                      at(row_rect(13 - first_))));
        view.activate = [this] { menu().push(new StereoScreen()); };
    }

    {
        MenuItem& item = add(MenuItem("apply", at(apply_rect)));
        item.activate = [this] { apply(); };
    }

    {
        MenuItem& item = add(MenuItem("enhanced", at(enhanced_rect)));
        item.activate = [this] { menu().push(new EnhancedScreen()); };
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

void DisplayScreen::add_row(int i, std::function<void(int)> step) {
    MenuItem& item = add(MenuItem(std::string(rows[static_cast<std::size_t>(i)].id),
                                  at(row_rect(i - first_))));
    item.adjust = step;
    item.activate = [step] { step(1); };
}

void DisplayScreen::live(const std::function<void()>& change) {
    change();
    menu().changed();
}

void DisplayScreen::apply() {
    if (!dirty()) {
        menu().show_toast("NOTHING TO APPLY");
        return;
    }

    const DisplayChoice previous = DisplayChoice::from(menu().settings());
    pending_.apply_to(menu().settings());
    menu().try_settings();
    menu().push(new KeepBox(previous));
}

std::string DisplayScreen::value(std::string_view id) const {
    const settings::MenuSettings& s = menu().settings();
    const auto& names = DisplayOptions::mode_names();
    if (id == "mode") {
        return std::string(names[static_cast<std::size_t>(
            static_cast<int>(pending_.mode))]);
    }
    if (id == "size") {
        return DisplayOptions::name(pending_.shown(modes_));
    }
    if (id == "vsync") {
        return std::string(DisplayOptions::name(
            DisplayOptions::in_effect(s.vsync, modes_.vsync)));
    }
    if (id == "scale") {
        const std::optional<int> in_use =
            menu().context().render_scale_in_use
                ? menu().context().render_scale_in_use()
                : std::nullopt;
        return DisplayOptions::scale_name(s.render_scale, in_use);
    }
    if (id == "brightness") {
        return percent(s.brightness);
    }
    if (id == "look") {
        return s.look == Look::Enhanced ? "ENHANCED" : "ORIGINAL";
    }
    if (id == "renderer") {
        return ViewStyles::name(s.style);
    }
    if (id == "ascii") {
        return ViewStyles::name(s.ascii_colour);
    }
    if (id == "fps") {
        return s.show_fps ? "ON" : "OFF";
    }
    if (id == "hud") {
        return s.hud_style == hud::HudStyle::Modern ? "MODERN" : "CLASSIC";
    }
    if (id == "hudart") {
        return s.hud_art == HudArtSet::HiRes ? "HI-RES" : "DOS";
    }
    if (id == "crosshair") {
        return std::string(hud::Crosshairs::name(s.crosshair));
    }
    if (id == "uiscale") {
        return hud::ui_scale_name(s.ui_scale);
    }
    if (id == "3dview") {
        return StereoOptions::mode_name(s.stereo) + " ...";
    }
    return {};
}

void DisplayScreen::draw(MenuPainter& p) {
    const retroeng::render::Rect panel{origin.x, origin.y, size().width,
                                       size().height};
    DosDialog::panel(p, panel);
    p.text_in(DosDialog::title_font, "DISPLAY",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);

    const DisplayChoice applied = DisplayChoice::from(menu().settings());
    for (int i = first_; i < static_cast<int>(rows.size()); ++i) {
        const Row& row = rows[static_cast<std::size_t>(i)];
        const retroeng::render::Rect box = at(value_box(i - first_));
        p.text(DosDialog::font, row.label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f, MenuPainter::text_pale);
        DosDialog::box(p, box);
        if (row.id == "brightness") {
            const settings::MenuSettings& s = menu().settings();
            const int w = (box.width - 2) *
                          (s.brightness - settings::MenuSettings::min_brightness) /
                          (settings::MenuSettings::max_brightness -
                           settings::MenuSettings::min_brightness);
            p.fill(retroeng::render::Rect{box.x + 1, box.y + 1, w,
                                          box.height - 2},
                   retroeng::Vec4{0.35f, 0.85f, 0.45f, 0.85f});
            p.text_in(DosDialog::font, value(row.id), box,
                      MenuPainter::text_pale);
            continue;
        }

        const bool changed =
            row.id == "mode"
                ? pending_.mode != applied.mode
                : row.id == "size" &&
                      !(pending_.shown(modes_) == applied.shown(modes_));
        // ASCII COLOUR is kept for RETRO ASCII: greyed under the other
        // renderers.
        const bool unused = row.id == "ascii" &&
                            menu().settings().style != settings::RenderStyle::Ascii;
        p.text_in(DosDialog::font, value(row.id), box,
                  changed ? DosDialog::pending
                          : unused ? DosDialog::greyed
                                   : MenuPainter::text_green);
    }

    DosDialog::button(p, at(apply_rect), "APPLY", dirty());
    DosDialog::button(p, at(enhanced_rect), EnhancedScreen::caption,
                      menu().settings().look == Look::Enhanced);
    if (!p.image_part(MenuLayout::options_image, MenuLayout::menu_palette,
                      MenuLayout::options_exit, at(exit_rect))) {
        DosDialog::button(p, at(exit_rect), "EXIT");
    }

    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

// --- KeepBox ---------------------------------------------------------------

KeepBox::KeepBox(DisplayChoice previous)
    : PanelScreen(std::string(MenuLayout::quit_image), box_size2,
                  MenuLayout::detail_scale),
      previous_(std::move(previous)) {}

void KeepBox::opened() {
    if (!items().empty()) {
        return;
    }

    const LayoutPoint offset{strip_at.x - strip.x, strip_at.y - strip.y};
    {
        MenuItem& item = add(MenuItem(
            "yes", at(retroeng::render::Rect{offset.x + MenuLayout::box_yes.x,
                                             offset.y + MenuLayout::box_yes.y,
                                             MenuLayout::box_yes.width,
                                             MenuLayout::box_yes.height})));
        item.lit = lit(std::string(MenuLayout::quit_lit),
                       LayoutPoint{offset.x + MenuLayout::box_lit_at.x,
                                   offset.y + MenuLayout::box_lit_at.y},
                       0);
        item.activate = [this] { keep(); };
    }
    {
        MenuItem& item = add(MenuItem(
            "no", at(retroeng::render::Rect{offset.x + MenuLayout::box_no.x,
                                            offset.y + MenuLayout::box_no.y,
                                            MenuLayout::box_no.width,
                                            MenuLayout::box_no.height})));
        item.lit = lit(std::string(MenuLayout::quit_lit),
                       LayoutPoint{offset.x + MenuLayout::box_lit_at.x,
                                   offset.y + MenuLayout::box_lit_at.y},
                       1);
        item.activate = [this] { revert(); };
    }
    highlight = 1;
}

void KeepBox::tick(float delta) {
    left_ -= delta;
    if (left_ <= 0.0f) {
        revert();
    }
}

void KeepBox::back() { revert(); }

void KeepBox::keep() {
    menu().pop();
    menu().changed();
}

void KeepBox::revert() {
    if (menu().current() != this) {
        return;
    }

    previous_.apply_to(menu().settings());
    menu().pop();
    menu().try_settings();
    menu().show_toast("DISPLAY SETTINGS REVERTED");
}

void KeepBox::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::font, "KEEP THESE SETTINGS?",
              at(retroeng::render::Rect{0, 6, size().width, 10}),
              MenuPainter::text_pale);
    const int left = static_cast<int>(
        std::ceil(std::max(left_, 0.0f)));
    p.text_in(DosDialog::font, "REVERTING IN " + std::to_string(left),
              at(retroeng::render::Rect{0, 18, size().width, 10}),
              DosDialog::pending);

    const retroeng::render::Rect target =
        at(retroeng::render::Rect{strip_at.x, strip_at.y, strip.width,
                                  strip.height});
    if (!p.image_part(MenuLayout::quit_image, MenuLayout::menu_palette, strip,
                      target)) {
        for (const MenuItem& item : items()) {
            DosDialog::button(p, item.rect, upper(item.id()));
        }
    }

    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

}  // namespace skynet::menu
