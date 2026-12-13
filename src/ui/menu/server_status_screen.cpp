// Port of SkyNet.Game/Menu/ServerStatusScreen.cs.

#include "ui/menu/server_status_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

#include "retroeng/net/master/master_announcer.h"
#include "retroeng/net/master/master_protocol.h"
#include "retroeng/render/bitmap_font.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/menu_system.h"
#include "net/dm_host.h"
#include "net/dm_server.h"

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

std::string fixed0(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(0) << value;
    return out.str();
}

std::string goal_name(net::DmGoal goal) {
    switch (goal) {
        case net::DmGoal::Points:
            return "POINTS";
        case net::DmGoal::Lives:
            return "LIVES";
        case net::DmGoal::Time:
            return "TIME";
        default:
            return "KILLS";
    }
}

std::string clock_text(double seconds) {
    const int whole = static_cast<int>(std::max(0.0, seconds));
    std::ostringstream out;
    out << whole / 60 << ':' << std::setw(2) << std::setfill('0')
        << whole % 60;
    return out.str();
}

}  // namespace

ServerStatusScreen::ServerStatusScreen(
    std::unique_ptr<net::DmDedicated> server)
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale),
      server_(std::move(server)) {}

void ServerStatusScreen::opened() {
    if (!items().empty()) {
        return;
    }

    MenuItem& next = add(MenuItem("next", at(next_rect)));
    next.activate = [this] { server_->next(); };

    MenuItem& quit_item = add(MenuItem("quit", at(quit_rect)));
    quit_item.activate = [this] { quit(); };

    highlight = 1;
}

void ServerStatusScreen::tick(float seconds) {
    if (!server_) {
        return;
    }

    server_->update(static_cast<double>(seconds));
    if (server_->stopped()) {
        quit();
    }
}

void ServerStatusScreen::back() {
    if (!server_) {
        MenuScreen::back();
        return;
    }

    MenuSystem& menu = this->menu();
    net::DmDedicated* server = server_.get();
    menu.push(ConfirmBox::stop_server(
        [server](float seconds) { server->update(static_cast<double>(seconds)); },
        [this, &menu] {
            menu.pop();
            quit();
        }));
}

void ServerStatusScreen::quit() {
    if (quit_) {
        return;
    }

    quit_ = true;
    if (server_) {
        server_->dispose();
        server_.reset();
    }
    menu().actions().stop_dedicated();
    menu().pop();
}

std::string ServerStatusScreen::public_tag() const {
    const retroeng::net::master::MasterAnnouncer* m =
        server_->host().master();
    if (m == nullptr) {
        return server_->config().public_game ? "  NOT LISTED" : "";
    }

    using retroeng::net::master::MasterEntryState;
    using retroeng::net::master::MasterReach;
    const std::optional<MasterEntryState> state = m->state();
    if (!state) {
        return m->master() ? "  MASTER SILENT" : "  MASTER LOOKUP";
    }

    switch (*state) {
        case MasterEntryState::Listed:
            return m->reach() == MasterReach::Direct ? "  LISTED"
                                                     : "  LISTED (NAT)";
        case MasterEntryState::Refused:
            return "  MASTER REFUSED";
        default:
            return "  MASTER CHECKING";
    }
}

std::pair<std::string, std::string> ServerStatusScreen::info() const {
    const net::DmDedicated& dedicated = *server_;
    const net::DmServer& server = dedicated.server();
    const net::DmSettings& s = server.settings();

    std::string state;
    if (std::optional<double> wait = dedicated.intermission()) {
        state = "NEXT MAP IN " + fixed0(*wait);
    } else if (s.round_seconds() > 0.0) {
        state = clock_text(server.time_left()) + " LEFT";
    } else {
        state = "NO TIME LIMIT";
    }

    std::ostringstream top;
    top << upper(dedicated.config().name) << "  PORT " << dedicated.port()
        << public_tag();

    std::ostringstream bottom;
    bottom << "MAP." << std::setw(3) << std::setfill('0') << s.map << ' '
           << upper(dedicated.arena()) << " (" << dedicated.rotation_index() + 1
           << '/' << dedicated.config().rotation.size() << ")  "
           << goal_name(s.goal) << ' ' << s.goal_limit << "  " << state;
    return {top.str(), bottom.str()};
}

std::string ServerStatusScreen::fit(MenuPainter& p, std::string text,
                                    int width) {
    std::optional<retroeng::render::BitmapFont>& font =
        p.font(DosDialog::font);
    if (!font) {
        return text;
    }

    while (text.size() > 1 && font->measure(text) > width) {
        text.pop_back();
    }
    return text;
}

void ServerStatusScreen::draw(MenuPainter& p) {
    const retroeng::render::Rect panel{origin.x, origin.y, size().width,
                                       size().height};
    DosDialog::panel(p, panel);
    p.text_in(DosDialog::title_font, "SERVER STATUS",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);

    // The server and the rotation.
    const std::pair<std::string, std::string> lines = info();
    const retroeng::render::Rect info = at(info_rect);
    DosDialog::box(p, info);
    p.text(DosDialog::font, lines.first, static_cast<float>(info.x) + 4.0f,
           static_cast<float>(info.y) + 3.0f, MenuPainter::text_green,
           retroeng::render::TextAlign::left, hud::TextOrigin::utf8);
    p.text(DosDialog::font, lines.second, static_cast<float>(info.x) + 4.0f,
           static_cast<float>(info.y) + 13.0f, MenuPainter::text_pale,
           retroeng::render::TextAlign::left, hud::TextOrigin::utf8);

    // The scoreboard.
    const retroeng::render::Rect list = at(players_rect);
    DosDialog::box(p, list);
    const std::vector<const net::DmPlayer*> board = net::DmServer::rank(
        server_->server().players(), server_->server().settings().goal);
    const net::DmServer& server = server_->server();
    std::ostringstream count;
    count << server.humans() << '/' << server.settings().max_players
          << " PLAYERS  " << server.bot_count() << " BOTS";
    p.text(DosDialog::font, count.str(),
           static_cast<float>(list.right()) - 4.0f,
           static_cast<float>(list.y) + 3.0f, DosDialog::greyed,
           retroeng::render::TextAlign::right);
    if (board.empty()) {
        p.text(DosDialog::font, "WAITING FOR PLAYERS",
               static_cast<float>(list.x) + 4.0f,
               static_cast<float>(list.y) + 3.0f, DosDialog::greyed);
    }

    for (int i = 0; i < std::min(rows - 1, static_cast<int>(board.size()));
         ++i) {
        const net::DmPlayer& pl = *board[static_cast<std::size_t>(i)];
        const float y = static_cast<float>(list.y) + 13.0f +
                        static_cast<float>(i * 10);
        p.text(DosDialog::font, upper(pl.name),
               static_cast<float>(list.x) + 4.0f, y,
               pl.bot ? DosDialog::greyed : MenuPainter::text_pale, retroeng::render::TextAlign::left,
               hud::TextOrigin::utf8);
        std::ostringstream score;
        score << pl.frags << " K  " << pl.deaths << " D  " << pl.points
              << " P";
        p.text(DosDialog::font, score.str(),
               static_cast<float>(list.x) + 150.0f, y, MenuPainter::text_green);
        std::string where = "BOT";
        if (!pl.bot) {
            where.clear();
            if (std::optional<retroeng::net::IpEndpoint> address =
                    server_->host().address_of(pl.id)) {
                where = address->address.text();
            }
        }
        p.text(DosDialog::font, where,
               static_cast<float>(list.right()) - 4.0f, y, DosDialog::greyed,
               retroeng::render::TextAlign::right);
    }

    // The last log lines, newest at the bottom.
    const retroeng::render::Rect log = at(log_rect);
    DosDialog::box(p, log);
    const std::vector<std::string>& lines_log = server_->lines();
    const int shown = std::min(log_rows, static_cast<int>(lines_log.size()));
    for (int i = 0; i < shown; ++i) {
        const std::string& line = lines_log[lines_log.size() -
                                            static_cast<std::size_t>(shown) +
                                            static_cast<std::size_t>(i)];
        p.text(DosDialog::font, fit(p, upper(line), log.width - 8),
               static_cast<float>(log.x) + 4.0f,
               static_cast<float>(log.y) + 3.0f + static_cast<float>(i * 10),
               DosDialog::greyed, retroeng::render::TextAlign::left,
               hud::TextOrigin::utf8);
    }

    DosDialog::button(p, at(next_rect), "NEXT MAP");
    DosDialog::button(p, at(quit_rect), "QUIT");
    if (const MenuItem* hl = highlighted();
        hl != nullptr && menu().current() == this) {
        p.highlight(*hl);
    }
}

}  // namespace skynet::menu
