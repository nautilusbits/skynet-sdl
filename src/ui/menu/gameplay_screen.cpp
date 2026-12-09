// Port of SkyNet.Game/Menu/GameplayScreen.cs.

#include "ui/menu/gameplay_screen.h"

#include <cctype>

#include "audio/sound_fonts.h"
#include "gameplay/campaign/full_pickups.h"
#include "gameplay/enemies/robot_ai.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/display_screen.h"
#include "ui/menu/menu_painter.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_system.h"

namespace skynet::menu {

namespace {

std::string upper(const std::string& text) {
    std::string out = text;
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

}  // namespace

GameplayScreen::GameplayScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

void GameplayScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::MenuSettings& s = menu().settings();
    row(0, [&s] {
        s.robot_ai = s.robot_ai == enemies::RobotAi::Improved
                         ? enemies::RobotAi::Classic
                         : enemies::RobotAi::Improved;
    });
    row(1, [&s] {
        s.full_pickups = s.full_pickups == campaign::FullPickups::Leave
                             ? campaign::FullPickups::Take
                             : campaign::FullPickups::Leave;
    });
    fonts_ = menu().context().sound_fonts ? menu().context().sound_fonts()
                                          : std::vector<std::string>{};
    row(music_row, [this] { flip_music(); });
    MenuItem& font = add(MenuItem(
        std::string(rows[static_cast<std::size_t>(font_row)].id),
        at(DisplayScreen::row_rect(font_row))));
    font.adjust = [this](int d) { live([this, d] { step_font(d); }); };
    font.activate = [this] { live([this] { step_font(1); }); };

    MenuItem& exit = add(MenuItem("exit", at(exit_rect)));
    exit.lit = lit(
        std::string(MenuLayout::options_lit),
        LayoutPoint{exit_rect.x - MenuLayout::options_exit.x +
                        MenuLayout::options_lit_at.x,
                    exit_rect.y - MenuLayout::options_exit.y +
                        MenuLayout::options_lit_at.y},
        11);
    exit.activate = [this] { menu().pop(); };

    highlight = 0;
}

void GameplayScreen::row(int i, std::function<void()> flip) {
    MenuItem& item = add(MenuItem(
        std::string(rows[static_cast<std::size_t>(i)].id),
        at(DisplayScreen::row_rect(i))));
    item.adjust = [this, flip](int) { live(flip); };
    item.activate = [this, flip] { live(flip); };
}

void GameplayScreen::flip_music() {
    settings::MenuSettings& s = menu().settings();
    if (s.music_synth == audio::MusicSynth::SoundFont || fonts_.empty()) {
        s.music_synth = audio::MusicSynth::Original;
        return;
    }

    s.music_synth = audio::MusicSynth::SoundFont;
    s.sound_font = fonts_[static_cast<std::size_t>(font_index())];
}

void GameplayScreen::step_font(int step) {
    if (fonts_.empty()) {
        return;
    }

    const int count = static_cast<int>(fonts_.size());
    const int i = ((font_index() + step) % count + count) % count;
    menu().settings().sound_font = fonts_[static_cast<std::size_t>(i)];
}

int GameplayScreen::font_index() const {
    const std::string wanted = upper(menu().settings().sound_font);
    for (std::size_t i = 0; i < fonts_.size(); ++i) {
        if (upper(fonts_[i]) == wanted) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void GameplayScreen::live(const std::function<void()>& change) {
    change();
    menu().changed();
}

std::string GameplayScreen::value(std::string_view id) const {
    if (id == "robotai") {
        return menu().settings().robot_ai == enemies::RobotAi::Improved
                   ? "IMPROVED"
                   : "CLASSIC";
    }
    if (id == "fullpickups") {
        return menu().settings().full_pickups == campaign::FullPickups::Leave
                   ? "LEAVE"
                   : "TAKE";
    }
    if (id == "music") {
        return menu().settings().music_synth == audio::MusicSynth::SoundFont &&
                       !fonts_.empty()
                   ? "SOUNDFONT"
                   : "ORIGINAL";
    }
    if (id == "soundfont") {
        return fonts_.empty() ? "NONE"
                              : audio::SoundFonts::label(
                                    fonts_[static_cast<std::size_t>(font_index())]);
    }
    return {};
}

std::string GameplayScreen::hint_of(std::string_view id) const {
    if (id == "robotai") {
        return menu().settings().robot_ai == enemies::RobotAi::Improved
                   ? "ROBOTS MOVE AND AIM SMARTER"
                   : "ROBOTS AS IN DOS";
    }
    if (id == "fullpickups") {
        return menu().settings().full_pickups == campaign::FullPickups::Leave
                   ? "ITEMS STAY WHEN STAT IS FULL"
                   : "ITEMS ALWAYS TAKEN, AS IN DOS";
    }
    if ((id == "music" || id == "soundfont") && fonts_.empty()) {
        return std::string(no_sound_font_hint);
    }
    if (id == "music") {
        return value("music") == "SOUNDFONT" ? "GENERAL MIDI FROM A .SF2 FILE"
                                             : "THE PORT'S BUILT-IN SYNTH";
    }
    if (id == "soundfont") {
        return "LEFT / RIGHT PICKS THE .SF2";
    }
    return {};
}

void GameplayScreen::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y,
                                               size().width, size().height});
    p.text_in(DosDialog::title_font, std::string(caption),
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);

    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Row& row_entry = rows[static_cast<std::size_t>(i)];
        const retroeng::render::Rect box =
            at(DisplayScreen::value_box(i));
        p.text(DosDialog::font, row_entry.label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f, MenuPainter::text_pale);
        DosDialog::box(p, box);
        const bool none = row_entry.id == "soundfont" && fonts_.empty();
        p.text_in(DosDialog::font, value(row_entry.id), box,
                  none ? greyed : MenuPainter::text_green);
    }

    // The hint of the highlighted row (none on EXIT).
    if (const MenuItem* h = highlighted(); h != nullptr) {
        const std::string hint = hint_of(h->id());
        if (!hint.empty()) {
            p.text_in(DosDialog::font, hint, at(hint_rect),
                      DosDialog::pending);
        }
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
