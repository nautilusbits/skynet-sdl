// Port of SkyNet.Game/Menu/DataNotice.cs: UNKNOWN GAME DATA (see
// data_notice.h).

#include "ui/menu/data_notice.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "retroeng/core/sha256.h"
#include "retroeng/render/bitmap_font.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/mods_screen.h"

namespace skynet::menu {

namespace {

using formats::GameKind;
using storage::DataCheck;
using storage::DataFile;

/// The most file names a game's line lists before "AND N MORE".
constexpr std::size_t listed_files = 4;

/// key()'s length in hex digits.
constexpr std::size_t key_length = 16;

constexpr const char* advice =
    "IT MAY DRAW OR PLAY WRONG. THE LOG (LOGS/SKYNET.LOG) LISTS EVERY FILE'S "
    "SIZE AND HASH: SEND IT TO US TO ADD THIS VERSION. IGNORE: NO MORE "
    "WARNINGS FOR THIS DATA.";

// As C#'s GameKind.ToString().
std::string game_name(GameKind game) {
    switch (game) {
    case GameKind::SkyNet:
        return "SkyNet";
    case GameKind::FutureShock:
        return "FutureShock";
    default:
        return "None";
    }
}

// One game's sentence, its list cut at listed_files.
std::string line(const DataCheck& check) {
    const std::string game =
        check.game == GameKind::FutureShock ? "FUTURE SHOCK" : "SKYNET";
    std::string names;
    const std::size_t shown = std::min(check.differs.size(), listed_files);
    for (std::size_t i = 0; i < shown; ++i) {
        names += (i > 0 ? ", " : "") + check.differs[i];
    }
    if (check.differs.size() > listed_files) {
        names += " AND " +
                 std::to_string(check.differs.size() - listed_files) + " MORE";
    }

    const char* verb = check.differs.size() == 1 ? "DIFFERS" : "DIFFER";
    return game + " DATA IS A VERSION THIS GAME DOES NOT KNOW (" + names +
           " " + verb + ").";
}

}  // namespace

DataNotice::DataNotice(std::vector<DataCheck> unknown, Ignore ignore)
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale),
      unknown_(std::move(unknown)),
      ignore_(std::move(ignore)) {}

std::string DataNotice::key(const std::vector<DataCheck>& unknown) {
    std::vector<std::string> files;
    for (const DataCheck& c : unknown) {
        for (const DataFile& f : c.files) {
            files.push_back(game_name(c.game) + ":" + f.name + ":" + f.sha256);
        }
    }
    std::sort(files.begin(), files.end());

    std::string joined;
    for (std::size_t i = 0; i < files.size(); ++i) {
        joined += (i > 0 ? ";" : "") + files[i];
    }
    return retroeng::sha256_hex(joined.data(), joined.size())
        .substr(0, key_length);
}

std::string DataNotice::text(const std::vector<DataCheck>& unknown) {
    std::string result;
    for (const DataCheck& c : unknown) {
        result += line(c) + " ";
    }
    return result + advice;
}

void DataNotice::opened() {
    if (!items().empty()) {
        return;
    }

    MenuItem& go_on = add(MenuItem("continue", at(continue_rect)));
    go_on.activate = [this] { menu().pop(); };

    MenuItem& stop = add(MenuItem("ignore", at(ignore_rect)));
    stop.activate = [this] { ignore(); };

    MenuItem& leave = add(MenuItem("quit", at(quit_rect)));
    leave.activate = [this] { menu().actions().quit(); };

    highlight = 0;
}

void DataNotice::back() {
    menu().pop();
}

// No more warnings for this data: saved with the settings.
void DataNotice::ignore() {
    if (ignore_) {
        ignore_(key(unknown_));
    }
    menu().changed();
    menu().pop();
}

void DataNotice::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y,
                                               size().width, size().height});
    p.text_in(DosDialog::title_font, title,
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    std::optional<retroeng::render::BitmapFont>& font = p.font(DosDialog::font);
    if (font) {
        const retroeng::render::Rect r = at(text_rect);
        float y = static_cast<float>(r.y);
        for (const std::string& row :
             ModsScreen::wrap(*font, text(unknown_), r.width)) {
            if (y + static_cast<float>(font->line_height()) >
                static_cast<float>(r.bottom())) {
                break;
            }
            p.text(DosDialog::font, row,
                   static_cast<float>(r.x) +
                       static_cast<float>(r.width) * 0.5f,
                   y, MenuPainter::text_green,
                   retroeng::render::TextAlign::centre);
            y += static_cast<float>(font->line_height() + 2);
        }
    }

    DosDialog::button(p, at(continue_rect), "CONTINUE");
    DosDialog::button(p, at(ignore_rect), "IGNORE");
    DosDialog::button(p, at(quit_rect), "QUIT");
    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

}  // namespace skynet::menu
