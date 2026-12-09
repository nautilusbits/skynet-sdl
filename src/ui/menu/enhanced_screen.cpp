// Port of SkyNet.Game/Menu/EnhancedScreen.cs.

#include "ui/menu/enhanced_screen.h"

#include <algorithm>
#include <cmath>

#include "core/look.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/enhanced_options.h"
#include "ui/menu/menu_painter.h"

namespace skynet::menu {

namespace {

constexpr retroeng::Vec4 greyed{0.45f, 0.5f, 0.5f, 1.0f};

}  // namespace

EnhancedScreen::EnhancedScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

bool EnhancedScreen::for_original() const {
    return menu().settings().look != Look::Enhanced;
}

void EnhancedScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    add_row(0, [&s](int step) {
        s.shadows = EnhancedOptions::step_shadows(s.shadows, step);
    });
    add_row(1, [&s](int step) {
        s.anti_aliasing =
            EnhancedOptions::step_anti_aliasing(s.anti_aliasing, step);
    });
    add_row(2, [&s](int step) {
        s.light_budget =
            EnhancedOptions::step_light_budget(s.light_budget, step);
    });

    {
        const retroeng::render::Rect bar = value_box(3);
        const retroeng::render::Rect row = row_rect(3);
        MenuItem& item = add(MenuItem(std::string(rows[3].id), at(row)));
        item.adjust = [this, &s](int step) {
            live([&s, step] {
                s.ambient = EnhancedOptions::step_ambient(s.ambient, step);
            });
        };
        item.activate = [this, &s] {
            live([&s] {
                s.ambient = s.ambient >= settings::MenuSettings::max_ambient
                                ? settings::MenuSettings::min_ambient
                                : EnhancedOptions::step_ambient(s.ambient, 1);
            });
        };
        item.click_at = [this, &s, bar, row](float t) {
            const float x = static_cast<float>(row.x) +
                            t * static_cast<float>(row.width);
            const float f = std::clamp(
                (x - static_cast<float>(bar.x)) /
                    static_cast<float>(bar.width),
                0.0f, 1.0f);
            const int steps = (settings::MenuSettings::max_ambient -
                               settings::MenuSettings::min_ambient) /
                              settings::MenuSettings::ambient_step;
            live([&s, f] {
                s.ambient =
                    settings::MenuSettings::min_ambient +
                    static_cast<int>(std::lround(f * static_cast<float>(steps))) *
                        settings::MenuSettings::ambient_step;
            });
        };
    }

    add_row(4, [&s](int) { s.ambient_occlusion = !s.ambient_occlusion; });
    add_row(5, [&s](int) { s.glow = !s.glow; });
    add_row(6, [&s](int step) {
        s.relief = EnhancedOptions::step_relief(s.relief, step);
    });
    add_row(7, [&s](int step) {
        s.particles = EnhancedOptions::step_particles(s.particles, step);
    });
    add_row(8, [&s](int step) {
        s.texture_filtering =
            EnhancedOptions::step_filter(s.texture_filtering, step);
    });
    add_row(9, [&s](int) { s.black_sky = !s.black_sky; });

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

void EnhancedScreen::add_row(int i, std::function<void(int)> step) {
    MenuItem& item = add(MenuItem(
        std::string(rows[static_cast<std::size_t>(i)].id), at(row_rect(i))));
    item.adjust = [this, step](int d) {
        live([step, d] { step(d); });
    };
    item.activate = [this, step] {
        live([step] { step(1); });
    };
}

void EnhancedScreen::live(const std::function<void()>& change) {
    change();
    menu().changed();
}

std::string EnhancedScreen::value(std::string_view id) const {
    const settings::MenuSettings& s = menu().settings();
    if (id == "shadows") {
        return EnhancedOptions::name(s.shadows);
    }
    if (id == "aa") {
        return EnhancedOptions::name(s.anti_aliasing);
    }
    if (id == "lights") {
        return EnhancedOptions::lights_name(s.light_budget);
    }
    if (id == "ambient") {
        return std::to_string(s.ambient) + "%";
    }
    if (id == "occlusion") {
        return s.ambient_occlusion ? "ON" : "OFF";
    }
    if (id == "glow") {
        return s.glow ? "ON" : "OFF";
    }
    if (id == "relief") {
        return EnhancedOptions::name(s.relief);
    }
    if (id == "particles") {
        return EnhancedOptions::name(s.particles);
    }
    if (id == "filter") {
        return EnhancedOptions::name(s.texture_filtering);
    }
    if (id == "sky") {
        return s.black_sky ? "ON" : "OFF";
    }
    return {};
}

void EnhancedScreen::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, "ENHANCED OPTIONS",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    const bool grey = for_original();
    const retroeng::Vec4 value_colour =
        grey ? greyed : MenuPainter::text_green;
    const retroeng::Vec4 label_colour =
        grey ? greyed : MenuPainter::text_pale;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Row& row = rows[static_cast<std::size_t>(i)];
        const retroeng::render::Rect box = at(value_box(i));
        p.text(DosDialog::font, row.label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f, label_colour);
        DosDialog::box(p, box);
        if (row.id == "ambient") {
            const settings::MenuSettings& s = menu().settings();
            const int w = (box.width - 2) *
                          (s.ambient - settings::MenuSettings::min_ambient) /
                          (settings::MenuSettings::max_ambient -
                           settings::MenuSettings::min_ambient);
            p.fill(retroeng::render::Rect{box.x + 1, box.y + 1, w,
                                          box.height - 2},
                   grey ? retroeng::Vec4{0.35f, 0.4f, 0.4f, 0.85f}
                        : retroeng::Vec4{0.35f, 0.85f, 0.45f, 0.85f});
            p.text_in(DosDialog::font, value(row.id), box, label_colour);
            continue;
        }

        p.text_in(DosDialog::font, value(row.id), box, value_colour);
    }

    if (grey) {
        p.text_in(DosDialog::font, std::string(original_note),
                  at(note_rect), DosDialog::pending);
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
