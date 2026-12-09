// Port of SkyNet.Game/Menu/MissionScreen.cs.

#include "ui/menu/mission_screen.h"

#include <algorithm>
#include <array>
#include <iomanip>
#include <sstream>

#include "retroeng/render/bitmap_font.h"
#include "assets/missions/mission_table.h"
#include "gameplay/hud/text_layout.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/tactical_preview.h"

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

std::string numbered(std::string_view head, int number) {
    std::ostringstream out;
    out << head << std::setw(3) << std::setfill('0') << number;
    return out.str();
}

std::string trimmed(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) {
        ++begin;
    }
    while (end > begin &&
           (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

}  // namespace

MissionScreen::MissionScreen(MissionBriefing briefing)
    : briefing_(std::move(briefing)),
      pages_(build_pages(briefing_)),
      dossiers_(briefing_.briefing ? briefing_.briefing->tactical()
                                   : std::vector<std::string>{}) {}

void MissionScreen::tick(float seconds) { clock_ += static_cast<double>(seconds); }

// The mission's place in the campaign, as DOS's stats screen counts it
// ("Level NN", 0x12cdb2): Future Shock's table skips 4 and 8; its number when
// the table has none.
int MissionScreen::ordinal(const MissionBriefing& m) {
    const missions::MissionTable table =
        missions::MissionTable::playable(m.game);
    const std::optional<missions::Mission> mission =
        table.by_number(m.mission);
    return mission ? table.index_of(*mission) + 1 : m.mission;
}

std::vector<BriefingPage> MissionScreen::build_pages(const MissionBriefing& m) {
    std::vector<BriefingPage> pages;

    // SkyNET draws BRIEF<map>.IMG in BRIEF2.COL; Future Shock the [NNN] picture
    // in BRIEF.COL.
    std::string scene;
    std::string scene_palette;
    if (m.game == formats::GameKind::FutureShock && m.briefing &&
        m.briefing->picture() >= 0) {
        scene = numbered("BRIEF", m.briefing->picture()) + ".IMG";
        scene_palette = std::string(MenuLayout::brief_palette);
    } else {
        scene = numbered("BRIEF", m.map) + ".IMG";
        scene_palette = std::string(MenuLayout::scene_palette);
    }

    if (!m.briefing) {
        pages.push_back(BriefingPage{scene, scene_palette,
                                     "MISSION " + std::to_string(ordinal(m)),
                                     std::string()});
        return pages;
    }

    const formats::Briefing& brief = *m.briefing;
    if (!brief.objectives().empty()) {
        pages.push_back(BriefingPage{
            scene, scene_palette,
            "MISSION " + std::to_string(ordinal(m)) + "  OBJECTIVES" +
                (m.restart ? " - RESTART" : ""),
            m.pilot.expand(brief.objectives())});
    }

    for (const formats::BriefingLine& line : brief.lines()) {
        if (line.text.empty()) {
            continue;
        }
        pages.push_back(BriefingPage{
            numbered("BRIEF", line.speaker) + ".IMG",
            std::string(MenuLayout::brief_palette), "INCOMING TRANSMISSION",
            m.pilot.expand(line.text)});
    }

    if (pages.empty()) {
        pages.push_back(BriefingPage{scene, scene_palette,
                                     "MISSION " + std::to_string(ordinal(m)),
                                     std::string()});
    }
    return pages;
}

void MissionScreen::opened() {
    if (!items().empty()) {
        return;
    }

    // The ids are the tab names, lower case.
    const std::array<std::string_view, 4> ids{
        "begin", "briefing", "tactical", "statistics"};
    for (std::size_t i = 0; i < MenuLayout::brief_tabs.size(); ++i) {
        const MissionTab picked = MenuLayout::brief_tabs[i].tab;
        MenuItem& item =
            add(MenuItem(std::string(ids[i]), MenuLayout::brief_tabs[i].rect));
        item.activate = [this, picked] { open(picked); };
    }

    {
        MenuItem& item = add(MenuItem("up", MenuLayout::brief_up));
        item.activate = [this] { step(-1); };
    }
    {
        MenuItem& item = add(MenuItem("down", MenuLayout::brief_down));
        item.activate = [this] { step(1); };
    }
    {
        MenuItem& item = add(MenuItem("picture", MenuLayout::brief_picture));
        item.activate = [this] { next_dossier(1); };
    }
    highlight = 0;  // BEGIN: Enter starts the mission, as in the Godot port.
    if (auto_play) {
        open(MissionTab::Briefing);
    }
}

void MissionScreen::open(MissionTab tab) {
    if (tab == MissionTab::Begin) {
        menu().begin_mission();
        return;
    }

    tab_ = tab;
    scroll_ = 0;
    if (tab != MissionTab::Briefing) {
        return;
    }

    // BRIEFING (tab handler 0x12d71a): the mission's movie, then the [EN]
    // page.
    page_ = 0;
    if (briefing_.movie) {
        menu().actions().play_movie(*briefing_.movie, MoviePlace::Briefing);
    }
}

void MissionScreen::step(int dir) {
    if (tab_ != MissionTab::Briefing && tab_ != MissionTab::Tactical) {
        return;
    }

    // The text first; TACTICAL has no pages past its end.
    if (scroll_text(dir) || tab_ == MissionTab::Tactical) {
        return;
    }

    if (dir > 0 && page_ < static_cast<int>(pages_.size()) - 1) {
        ++page_;
        scroll_ = 0;
        line_count_ = 0;
    } else if (dir < 0 && page_ > 0) {
        --page_;
        scroll_ = 0;
        line_count_ = 0;
    }
}

// One line of the shown text down or up; false at its end.
bool MissionScreen::scroll_text(int dir) {
    const int max_scroll = std::max(0, line_count_ - visible_lines_);
    if (dir > 0 && scroll_ < max_scroll) {
        ++scroll_;
        return true;
    }

    if (dir < 0 && scroll_ > 0) {
        --scroll_;
        return true;
    }

    return false;
}

void MissionScreen::next_dossier(int dir) {
    if (tab_ == MissionTab::Tactical && !dossiers_.empty()) {
        const int count = static_cast<int>(dossiers_.size());
        dossier_ = ((dossier_ + dir) % count + count) % count;
        scroll_ = 0;
    }
}

bool MissionScreen::intercept(const MenuInput& input) {
    if (input.up || input.down) {
        step(input.down ? 1 : -1);
        return true;
    }

    // The wheel scrolls as the arrows do; on TACTICAL it changes the unit.
    if (input.wheel != 0.0f) {
        const int dir = input.wheel < 0.0f ? 1 : -1;
        if (tab_ == MissionTab::Tactical) {
            next_dossier(dir);
        } else {
            step(dir);
        }
        return true;
    }

    if (input.left || input.right) {
        const int tabs = static_cast<int>(MenuLayout::brief_tabs.size());
        const int tab = std::clamp(highlight, 0, tabs - 1);
        highlight = (tab + (input.right ? 1 : tabs - 1)) % tabs;
        return true;
    }

    return false;
}

void MissionScreen::back() { menu().quit_to_title(); }

void MissionScreen::draw(MenuPainter& p) {
    p.fill_window(MenuPainter::black);
    std::string text;
    std::string title;
    switch (tab_) {
        case MissionTab::Briefing: {
            const BriefingPage& page =
                pages_[static_cast<std::size_t>(
                    std::min(page_, static_cast<int>(pages_.size()) - 1))];
            if (!p.image(page.picture, page.palette, MenuLayout::brief_picture)) {
                const BriefingPage& first = pages_.front();
                p.image(first.picture, first.palette,
                        MenuLayout::brief_picture);
            }

            title = page.title;
            text = page.text;
            break;
        }
        case MissionTab::Tactical: {
            p.image(MenuLayout::tactical_backdrop,
                    MenuLayout::tactical_palette, MenuLayout::brief_picture);
            if (dossiers_.empty()) {
                text = "NO TACTICAL DATA FOR THIS MISSION.";
            } else {
                const std::string& name =
                    dossiers_[static_cast<std::size_t>(dossier_)];
                p.tactical().draw(
                    name, p.frame().canvas(MenuLayout::brief_picture), clock_);
                title = upper(name) + "  " + std::to_string(dossier_ + 1) + "/" +
                        std::to_string(dossiers_.size());
                std::optional<std::string>& dossier =
                    p.brief_text(name + ".TXT");
                text = dossier ? flatten(*dossier) : std::string();
            }

            break;
        }
        case MissionTab::Statistics:
            p.image(MenuLayout::tactical_backdrop,
                    MenuLayout::tactical_palette, MenuLayout::brief_picture);
            draw_statistics(p);
            break;
        default:
            break;
    }

    if (!p.image(MenuLayout::brief_panel, MenuLayout::brief_palette,
                 MenuLayout::brief_panel_rect.x,
                 MenuLayout::brief_panel_rect.y)) {
        p.fill(MenuLayout::brief_panel_rect,
               retroeng::Vec4{0.1f, 0.16f, 0.16f, 1.0f});
    }

    for (const BriefTab& tab : MenuLayout::brief_tabs) {
        if (!p.image(tab.tab == tab_ ? tab.green : tab.grey,
                     MenuLayout::brief_palette, tab.rect.x, tab.rect.y)) {
            p.fill(tab.rect, tab.tab == tab_
                                 ? retroeng::Vec4{0.2f, 0.5f, 0.25f, 1.0f}
                                 : retroeng::Vec4{0.3f, 0.3f, 0.3f, 1.0f});
            p.text_in("FONT0004.FNT", tab_name(tab.tab), tab.rect,
                      MenuPainter::text_pale);
        }
    }

    draw_text(p, title, text);
    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this && h->id() != "picture") {
        p.highlight(h->rect);
    }
}

void MissionScreen::draw_statistics(MenuPainter& p) {
    const std::vector<std::pair<std::string, std::string>>& rows =
        briefing_.statistics;
    const std::string header =
        !briefing_.statistics_header.empty()
            ? briefing_.statistics_header
            : (rows.empty() ? std::string(no_statistics) : std::string());
    std::optional<retroeng::render::BitmapFont>& font = p.font(stats_font);
    const int pitch = (font ? font->line_height() : 8) + stats_row_gap;
    if (!header.empty()) {
        std::vector<std::string> lines;
        if (font) {
            retroeng::render::BitmapFont& f = *font;
            const hud::Advance advance = [&f](char c) {
                return f.advance(static_cast<int>(static_cast<unsigned char>(c)));
            };
            lines = hud::lines(hud::wrap(
                header, advance, 320 - 2 * stats_header_at.x));
        } else {
            lines.push_back(header);
        }

        for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
            p.text(stats_font, lines[static_cast<std::size_t>(i)],
                   static_cast<float>(stats_header_at.x),
                   static_cast<float>(stats_header_at.y + i * pitch),
                   MenuPainter::text_pale);
        }
    }

    for (int i = 0; i < std::min(static_cast<int>(rows.size()), 4); ++i) {
        const LayoutPoint at =
            i < 2 ? stats_mission_at : stats_career_at;
        const int y = at.y + (i % 2) * pitch;
        p.text(stats_font, rows[static_cast<std::size_t>(i)].first,
               static_cast<float>(at.x), static_cast<float>(y),
               MenuPainter::text_pale);
        p.text(stats_font, rows[static_cast<std::size_t>(i)].second,
               static_cast<float>(at.x + stats_value_offset),
               static_cast<float>(y), MenuPainter::text_green);
    }
}

void MissionScreen::draw_text(MenuPainter& p, const std::string& title,
                              const std::string& text) {
    std::optional<retroeng::render::BitmapFont>& font = p.font(text_font);
    if (!font) {
        return;
    }

    std::vector<std::string> lines;
    if (!title.empty()) {
        lines.push_back(title);
    }

    if (!text.empty()) {
        retroeng::render::BitmapFont& f = *font;
        const hud::Advance advance = [&f](char c) {
            return f.advance(static_cast<int>(static_cast<unsigned char>(c)));
        };
        const std::vector<std::string> body =
            hud::lines(hud::wrap(text, advance, MenuLayout::brief_text.width));
        lines.insert(lines.end(), body.begin(), body.end());
    }

    const int pitch = font->line_height() + 1;
    visible_lines_ = std::max(1, MenuLayout::brief_text.height / pitch);
    line_count_ = static_cast<int>(lines.size());
    scroll_ = std::min(scroll_, std::max(0, line_count_ - visible_lines_));
    for (int i = 0; i < visible_lines_ &&
                    scroll_ + i < static_cast<int>(lines.size());
         ++i) {
        const int row = scroll_ + i;
        const retroeng::Vec4 colour =
            row == 0 && !title.empty() ? MenuPainter::text_green
                                       : MenuPainter::text_pale;
        p.text(text_font, lines[static_cast<std::size_t>(row)],
               static_cast<float>(MenuLayout::brief_text.x),
               static_cast<float>(MenuLayout::brief_text.y + i * pitch),
               colour);
    }
}

std::string MissionScreen::flatten(std::string_view text) {
    std::string out;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t end = text.find('\n', at);
        std::string line(trimmed(text.substr(
            at, end == std::string_view::npos ? text.size() - at : end - at)));
        if (!line.empty() && !(line.front() == '[' && line.back() == ']')) {
            if (!out.empty()) {
                out += ' ';
            }
            out += line;
        }

        if (end == std::string_view::npos) {
            break;
        }
        at = end + 1;
    }
    return out;
}

std::string MissionScreen::tab_name(MissionTab tab) {
    switch (tab) {
        case MissionTab::Begin:
            return "BEGIN";
        case MissionTab::Briefing:
            return "BRIEFING";
        case MissionTab::Tactical:
            return "TACTICAL";
        case MissionTab::Statistics:
            return "STATISTICS";
    }
    return {};
}

}  // namespace skynet::menu
