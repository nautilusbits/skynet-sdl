#pragma once

// Port of SkyNet.Game/Menu/MissionScreen.cs: the mission screen (FUN_0012c300),
// the BUTTON04..11 tabs BEGIN / BRIEFING / TACTICAL / STATISTICS across the top,
// the picture under them, MENU000.IMG at the bottom with the text and its
// up / down arrows.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/briefing.h"
#include "formats/game_data.h"
#include "gameplay/campaign/pilot.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_system.h"

namespace skynet::menu {

/// What the mission screen shows: the mission, its start map (the
/// BRIEF<map>.IMG picture) and its briefing script; the STATISTICS header and
/// rows when the caller has them.
struct MissionBriefing {
    formats::GameKind game = formats::GameKind::None;
    int mission = 0;
    int map = 0;
    std::optional<formats::Briefing> briefing;
    bool restart = false;

    std::vector<std::pair<std::string, std::string>> statistics;
    /// The line over the rows (Stat_Header), or Stat_NotAvail when there are
    /// none; empty: NoStatistics.
    std::string statistics_header;
    /// The name and call sign the briefing's #N / #C codes stand for.
    campaign::Pilot pilot;
    /// The movie the BRIEFING tab plays first (Mission::briefing_movie);
    /// nullopt: none.
    std::optional<std::string> movie;
};

/// One page of the BRIEFING tab: its picture (.IMG and palette), title and
/// text.
struct BriefingPage {
    std::string picture;
    std::string palette;
    std::string title;
    std::string text;
};

/// The mission screen: BEGin / BRIEFING / TACTICAL / STATISTICS; the BRIEFING
/// pages through the objectives, then one page per dialogue turn with the
/// speaker's portrait; TACTICAL shows the [TA] dossiers, each unit's model
/// spinning over TACTBAK.IMG; STATISTICS the caller's rows. Left / right pick
/// a tab, Accept opens it (BEGIN starts the mission), up / down scroll the text
/// and turn the pages, Esc goes to the title.
class MissionScreen final : public MenuScreen {
public:
    static constexpr std::string_view text_font = "FONT0000.FNT";
    static constexpr std::string_view stats_font = "FONT0003.FNT";
    /// STRINGS.PRS Stat_NotAvail, for a caller that gives no header.
    static constexpr std::string_view no_statistics =
        "STATS ARE NOT YET AVAILABLE.";

    /// The STATISTICS page's layout: the header at (15, 25) wrapped to
    /// 320 - 2*15; the mission's two rows from (15, 60), the career's two from
    /// (15, 100), the second of each pair a line and 3 pixels lower; each value
    /// 220 right of its label.
    static constexpr LayoutPoint stats_header_at{15, 25};
    static constexpr LayoutPoint stats_mission_at{15, 60};
    static constexpr LayoutPoint stats_career_at{15, 100};
    static constexpr int stats_value_offset = 220;
    static constexpr int stats_row_gap = 3;

    explicit MissionScreen(MissionBriefing briefing);

    std::string name() const override { return "mission"; }
    bool over_game() const override { return false; }
    void tick(float seconds) override;
    void opened() override;
    bool intercept(const MenuInput& input) override;
    void back() override;
    void draw(MenuPainter& painter) override;

    const std::vector<BriefingPage>& pages() const { return pages_; }
    const std::vector<std::string>& dossiers() const { return dossiers_; }
    MissionTab tab() const { return tab_; }
    int page() const { return page_; }
    /// The first text line shown on the page.
    int scroll() const { return scroll_; }
    int dossier() const { return dossier_; }

    static std::vector<BriefingPage> build_pages(const MissionBriefing& m);

    void open(MissionTab tab);
    /// Down / up: scrolls the page's text, past its end to the next page
    /// (TACTICAL: the dossier's text only; the wheel and a click on the model
    /// change the unit, #29).
    void step(int dir);

    /// Opens on the BRIEFING tab's movie (the mission's first briefing;
    /// MenuSystem::open_mission).
    bool auto_play = false;

private:
    bool scroll_text(int dir);
    static int ordinal(const MissionBriefing& m);
    void next_dossier(int dir);
    /// The header, then the rows two by two: the mission's, then the career's.
    void draw_statistics(MenuPainter& p);
    void draw_text(MenuPainter& p, const std::string& title,
                   const std::string& text);
    static std::string flatten(std::string_view text);
    static std::string tab_name(MissionTab tab);

    MissionBriefing briefing_;
    std::vector<BriefingPage> pages_;
    std::vector<std::string> dossiers_;
    int line_count_ = 0;
    int visible_lines_ = 5;
    double clock_ = 0.0;
    MissionTab tab_ = MissionTab::Briefing;
    int page_ = 0;
    int scroll_ = 0;
    int dossier_ = 0;
};

}  // namespace skynet::menu
