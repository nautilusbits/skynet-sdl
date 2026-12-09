// Port of DosDialog in SkyNet.Game/Menu/DisplayScreen.cs.

#include "ui/menu/dos_dialog.h"

#include "ui/menu/menu_painter.h"

namespace skynet::menu {

void DosDialog::panel(MenuPainter& p, const retroeng::render::Rect& r) {
    if (!p.image_tiled(MenuLayout::options_image, MenuLayout::menu_palette,
                       stone, r)) {
        p.fill(r, retroeng::Vec4{0.12f, 0.17f, 0.17f, 1.0f});
    }

    bevel(p, r, true);
}

void DosDialog::plain(MenuPainter& p, const retroeng::render::Rect& r) {
    if (!p.image_tiled(MenuLayout::options_image, MenuLayout::menu_palette,
                       stone, r)) {
        p.fill(r, retroeng::Vec4{0.12f, 0.17f, 0.17f, 1.0f});
    }
}

void DosDialog::bevel(MenuPainter& p, const retroeng::render::Rect& r,
                      bool raised) {
    const retroeng::Vec4& a = raised ? light : dark;
    const retroeng::Vec4& b = raised ? dark : light;
    p.fill(retroeng::render::Rect{r.x, r.y, r.width, 1}, a);
    p.fill(retroeng::render::Rect{r.x, r.y, 1, r.height}, a);
    p.fill(retroeng::render::Rect{r.x, r.bottom() - 1, r.width, 1}, b);
    p.fill(retroeng::render::Rect{r.right() - 1, r.y, 1, r.height}, b);
}

void DosDialog::box(MenuPainter& p, const retroeng::render::Rect& r) {
    if (!p.image_part(MenuLayout::options_image, MenuLayout::menu_palette,
                      well, r)) {
        p.fill(r, retroeng::Vec4{0.03f, 0.05f, 0.06f, 1.0f});
        bevel(p, r, false);
    }
}

void DosDialog::button(MenuPainter& p, const retroeng::render::Rect& r,
                       std::string_view caption, bool enabled) {
    panel(p, r);
    p.text_in(title_font, std::string(caption), r,
              enabled ? MenuPainter::text_pale : greyed);
}

}  // namespace skynet::menu
