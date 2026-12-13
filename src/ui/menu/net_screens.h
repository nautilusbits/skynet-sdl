#pragma once

// Port of SkyNet.Game/Menu/NetScreens.cs: NETJOIN1.IMG (NEW GAME / JOIN GAME /
// EXIT), NETMENU1.IMG made live for hosting and joining (the Godot port's
// menu.gd), the LAN and INTERNET game lists with their discovery browsers, and
// what START hands the game.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/net/lan_discovery.h"
#include "retroeng/net/master/master_browser.h"
#include "retroeng/net/net_address.h"
#include "formats/net_level_list.h"
#include "gameplay/hud/hud_font.h"
#include "ui/menu/list_scroll.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_item.h"
#include "settings/menu_settings.h"
#include "ui/menu/screens.h"
#include "net/dm_avatar_table.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"

namespace skynet::menu {

/// NETJOIN1.IMG, NEW GAME -> MULTI-PLAYER: NEW GAME hosts, JOIN GAME looks for
/// games, EXIT goes back.
class MultiplayerScreen final : public PanelScreen {
public:
    MultiplayerScreen();

    std::string name() const override { return "multiplayer"; }
    void opened() override;
};

/// NETMENU1.IMG made live, the base of the host and join screens: the baked
/// boxes hold the values in the menus' small font, text and number boxes take
/// typing while highlighted, choice boxes cycle on Accept or left / right,
/// START / EXIT light with NETMENU2.CFA. The fields DOS's screen did not have
/// go in the message box along the bottom.
class NetMenuScreen : public PanelScreen {
public:
    static constexpr retroeng::Vec4 label{0.8f, 0.85f, 0.85f, 1.0f};
    static constexpr retroeng::Vec4 hint{0.6f, 0.66f, 0.66f, 1.0f};
    static constexpr retroeng::Vec4 field_fill{0.16f, 0.19f, 0.2f, 1.0f};
    static constexpr retroeng::Vec4 cursor{1.0f, 0.85f, 0.4f, 1.0f};

    /// A box that takes typing: its text, how long, digits only (with the
    /// range START clamps to), and whether the next digit replaces it.
    struct TextField {
        std::string value;
        int max_length = 0;
        bool digits = false;
        int min = 0;
        int max = 0;
        /// Letters as typed (an address) rather than upper case (a name).
        bool keep_case = false;
        /// Shown as stars (a password).
        bool mask = false;
        bool centred = false;
        bool fresh = false;

        int number(int fallback) const;
    };

    /// Only while a text or number box is highlighted: an on-screen keyboard
    /// would cover START / EXIT.
    bool takes_text() const override;
    bool intercept(const MenuInput& input) override;
    /// Back on a touch screen with a box in use closes the keyboard and
    /// stays.
    void back() override;

    /// TYPE (the avatar's class) as the left box names it.
    static std::string class_name(bool terminator);

    /// What `cls` is under `rules`: DOS's health, the class's aids and its
    /// pace.
    static std::vector<std::string> class_lines(net::DmClass cls,
                                                net::DmClassRules rules);

protected:
    NetMenuScreen();

    TextField& field(std::string_view id);

    MenuItem& add_text(std::string_view id, const retroeng::render::Rect& box,
                       std::string value, int max_length,
                       bool keep_case = false,
                       std::function<void()> accept = nullptr,
                       bool mask = false);
    MenuItem& add_number(std::string_view id,
                         const retroeng::render::Rect& box, int value, int min,
                         int max);
    /// A box that cycles: Accept or a click the next value, left / right
    /// either way.
    MenuItem& add_choice(std::string_view id,
                         const retroeng::render::Rect& box,
                         std::function<std::string()> text,
                         std::function<void(int)> step);
    /// A value shown in a box, not chosen there.
    void show(const retroeng::render::Rect& box,
              std::function<std::string()> text, bool centred = true);
    /// A caption in the message box.
    void caption(const retroeng::render::Rect& box, std::string text);

    void add_start_exit(std::function<void()> start);

    /// The saved avatar when it is one of the saved class, else that class's
    /// default.
    static int saved_avatar(const settings::NetMenuSettings& net);

    /// The master server of this run.
    static std::string master_address(MenuSystem& menu);
    /// The name the others see: the network screens' last, else the new-game
    /// dialog's call sign or name, else PLAYER.
    static std::string default_name(const settings::MenuSettings& s);
    std::string player_name();

    void draw_contents(MenuPainter& painter) override;

    /// A value in its box: centred, or from the left (the end kept when it is
    /// too long).
    static void value(MenuPainter& p, const retroeng::render::Rect& box,
                      std::string text, bool centred,
                      const std::optional<std::string>& cursor_text,
                      const std::optional<retroeng::Vec4>& colour,
                      hud::TextOrigin origin);

private:
    bool on_screen_keyboard() const;

    struct Shown {
        retroeng::render::Rect box;
        std::function<std::string()> text;
        bool centred = true;
    };
    struct Label {
        retroeng::render::Rect box;
        std::string text;
    };

    std::map<std::string, TextField> fields_;
    std::vector<Shown> shown_;
    std::vector<Label> labels_;
    int last_highlight_ = -1;
};

/// NETMENU1.IMG for NEW GAME (hosting): NAME, SKILL LEVEL, AREA, MAX #
/// PLAYERS, TIME, GOAL and its limit, the arena's SCORING, the item counts and
/// REPLENISH, the left box's avatar and class, and the message box BOTS, PORT,
/// CHEATS, DEDICATED, PUBLIC, PASSWORD and CLASSES.
class NetHostScreen final : public NetMenuScreen {
public:
    NetHostScreen() = default;

    std::string name() const override { return "nethost"; }
    void opened() override;
    void tick(float seconds) override;

    /// The arena chosen.
    const formats::NetLevel* arena() const;
    /// The avatar chosen in the left box.
    net::DmAvatarLook avatar() const;
    /// NETMENU1's LOCKED box: Y while the PASSWORD box holds a password.
    std::string locked();

    /// What START hosts with.
    net::DmRunOptions options();

    /// Where the avatar turns: the left box under its name, above the class.
    static constexpr retroeng::render::Rect avatar_area{
        MenuLayout::net_left_box.x + 2, MenuLayout::net_left_box.y + 20,
        MenuLayout::net_left_box.width - 4, 53};
    /// The class pick: the left box.
    static constexpr retroeng::render::Rect class_area =
        MenuLayout::net_left_box;

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void pick_avatar(int step);
    std::string score(const std::function<int(const formats::NetLevel&)>& pick);
    void from_arena(const settings::NetMenuSettings* saved);
    void start_host();

    std::vector<formats::NetLevel> levels_;
    int arena_ = -1;
    int skill_ = 1;
    bool replenish_ = false;
    int avatar_ = 1;
    double clock_ = 0.0;
    bool cheats_ = false;
    bool dedicated_ = false;
    bool public_ = false;
    net::DmClassRules classes_ = net::DmClassRules::Balanced;
    net::DmGoal goal_ = net::DmGoal::Kills;
};

/// One game of the join screen's list: a LAN discovery reply or a master
/// server's entry (its ping measured straight to the game port; `via_master`:
/// joined through the master's NAT introduction).
struct JoinRow {
    std::string name;
    std::string map;
    int players = 0;
    int max = 0;
    int bots = 0;
    bool password = false;
    std::optional<int> ping_ms;
    retroeng::net::IpAddress address;
    int port = 0;
    bool via_master = false;
    bool nat = false;

    std::string endpoint() const {
        return address.text() + ":" + std::to_string(port);
    }
};

/// NETMENU1.IMG for JOIN GAME: the LAN and INTERNET tabs, the games, the
/// address and password boxes, and START.
class NetJoinScreen final : public NetMenuScreen {
public:
    static constexpr int rows = 4;
    static constexpr int row_height = 16;
    static constexpr retroeng::render::Rect lan_tab{
        MenuLayout::net_left_box.x + 2, MenuLayout::net_left_box.y + 2, 58, 10};
    static constexpr retroeng::render::Rect internet_tab{
        MenuLayout::net_left_box.x + 61, MenuLayout::net_left_box.y + 2, 58, 10};

    NetJoinScreen() = default;

    std::string name() const override { return "netjoin"; }
    void opened() override;
    void closed() override;
    void tick(float seconds) override;
    bool intercept(const MenuInput& input) override;
    void back() override;

    /// The games of the tab shown, as listed.
    const std::vector<JoinRow>& games() const;
    /// The INTERNET tab is up.
    bool on_internet() const { return internet_tab_; }
    /// The first game shown in the rows.
    int scroll() const { return scroll_; }
    const std::string& status() const { return status_; }
    /// NETMENU1's LOCKED box: Y when the game AREA describes has a password,
    /// N when it has none, empty with no game chosen.
    std::string locked();

    /// LAN or INTERNET; Accept on the tab already shown asks the master
    /// again.
    void show_tab(bool internet);

    static retroeng::render::Rect row(int i) {
        return retroeng::render::Rect{MenuLayout::net_left_box.x + 2,
                                      MenuLayout::net_left_box.y + 13 +
                                          row_height * i,
                                      MenuLayout::net_left_box.width - 4,
                                      row_height};
    }

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void update_rows();
    void update_status();
    std::string arena_name(const JoinRow& g);
    std::optional<JoinRow> chosen();
    void join(int index);
    void join_address();
    void connect(std::string host, int port, bool via_master);
    /// A tab: the shown one filled and lit.
    static void tab(MenuPainter& p, const retroeng::render::Rect& box,
                    std::string_view text, bool on);
    /// A 5 x 7 padlock (a passworded game).
    static void lock(MenuPainter& p, int x, int y);

    std::unique_ptr<retroeng::net::DiscoveryBrowser> browser_;
    bool browser_tried_ = false;
    std::unique_ptr<retroeng::net::master::MasterBrowser> master_;
    bool master_tried_ = false;
    std::string master_address_;
    double clock_ = 0.0;
    std::vector<JoinRow> lan_;
    std::vector<JoinRow> internet_;
    int avatar_ = 1;
    bool internet_tab_ = false;
    int scroll_ = 0;
    ListScroll rows_scroll_{rows, row_height};
    std::string status_;
};

}  // namespace skynet::menu
