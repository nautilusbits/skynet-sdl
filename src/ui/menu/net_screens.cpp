// Port of SkyNet.Game/Menu/NetScreens.cs.

#include "ui/menu/net_screens.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

#include "retroeng/render/bitmap_font.h"
#include "ui/menu/avatar_preview.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/server_status_screen.h"
#include "net/dm_lan.h"
#include "net/dm_state.h"

namespace skynet::menu {

namespace {

using retroeng::render::Rect;
using retroeng::render::TextAlign;

/// A float as the screens print a speed: "0.9", "1".
std::string trim_decimal(float f) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << f;
    std::string text = out.str();
    while (!text.empty() && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    return text;
}

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

/// "POINTS", "KILLS", "LIVES", "TIME".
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

/// System.Drawing.Rectangle.Contains(Rectangle).
bool contains(const Rect& outer, const Rect& inner) {
    return inner.left() >= outer.left() && inner.right() <= outer.right() &&
           inner.top() >= outer.top() && inner.bottom() <= outer.bottom();
}

}  // namespace

// --- MultiplayerScreen -----------------------------------------------------

MultiplayerScreen::MultiplayerScreen()
    : PanelScreen(std::string(MenuLayout::net_choice_image),
                  MenuLayout::net_choice_size, MenuLayout::net_choice_scale) {
    origin = MenuLayout::net_choice_origin;
}

void MultiplayerScreen::opened() {
    if (!items().empty()) {
        return;
    }

    // NETJOIN2.CFA's frame on the panel (not the screen's corner).
    auto lit_frame = [this](int frame) {
        return lit(std::string(MenuLayout::net_choice_lit),
                   MenuLayout::net_choice_lit_at, frame);
    };

    MenuItem& new_game =
        add(MenuItem("new", at(MenuLayout::net_choice_new)));
    new_game.lit = lit_frame(0);
    new_game.activate = [this] { menu().push(new NetHostScreen()); };

    MenuItem& join = add(MenuItem("join", at(MenuLayout::net_choice_join)));
    join.lit = lit_frame(1);
    join.activate = [this] { menu().push(new NetJoinScreen()); };

    MenuItem& exit = add(MenuItem("exit", at(MenuLayout::net_choice_exit)));
    exit.lit = lit_frame(2);
    exit.activate = [this] { menu().pop(); };

    highlight = 0;
}

// --- NetMenuScreen ---------------------------------------------------------

NetMenuScreen::NetMenuScreen()
    : PanelScreen(std::string(MenuLayout::net_menu_image),
                  MenuLayout::net_menu_size, MenuLayout::net_menu_scale) {
    origin = LayoutPoint{0, 0};
}

int NetMenuScreen::TextField::number(int fallback) const {
    if (value.empty()) {
        return fallback;
    }
    int n = 0;
    for (char c : value) {
        if (c < '0' || c > '9') {
            return fallback;
        }
        n = n * 10 + (c - '0');
        if (n > 100000000) {
            return fallback;
        }
    }
    return std::clamp(n, min, max);
}

NetMenuScreen::TextField& NetMenuScreen::field(std::string_view id) {
    return fields_[std::string(id)];
}

MenuItem& NetMenuScreen::add_text(std::string_view id, const Rect& box,
                                  std::string value, int max_length,
                                  bool keep_case, std::function<void()> accept,
                                  bool mask) {
    TextField f;
    f.value = std::move(value);
    f.max_length = max_length;
    f.keep_case = keep_case;
    f.mask = mask;
    fields_[std::string(id)] = std::move(f);
    MenuItem& item = add(MenuItem(std::string(id), box));
    item.activate = std::move(accept);
    return item;
}

MenuItem& NetMenuScreen::add_number(std::string_view id, const Rect& box,
                                    int value, int min, int max) {
    TextField f;
    f.value = std::to_string(value);
    f.max_length = static_cast<int>(std::to_string(max).size());
    f.digits = true;
    f.min = min;
    f.max = max;
    f.centred = true;
    const std::string key(id);
    fields_[key] = std::move(f);
    MenuItem& item = add(MenuItem(key, box));
    item.adjust = [this, key, min, max](int d) {
        TextField& field = fields_[key];
        field.value = std::to_string(
            std::clamp(field.number(min) + d, min, max));
        field.fresh = true;
    };
    return item;
}

MenuItem& NetMenuScreen::add_choice(std::string_view id, const Rect& box,
                                    std::function<std::string()> text,
                                    std::function<void(int)> step) {
    shown_.push_back(Shown{box, text, true});
    MenuItem& item = add(MenuItem(std::string(id), box));
    item.activate = [step] { step(1); };
    item.adjust = std::move(step);
    return item;
}

void NetMenuScreen::show(const Rect& box, std::function<std::string()> text,
                         bool centred) {
    shown_.push_back(Shown{box, std::move(text), centred});
}

void NetMenuScreen::caption(const Rect& box, std::string text) {
    labels_.push_back(Label{box, std::move(text)});
}

void NetMenuScreen::add_start_exit(std::function<void()> start) {
    MenuItem& start_item = add(MenuItem("start", MenuLayout::net_start));
    start_item.lit = LitArt{std::string(MenuLayout::net_menu_lit), 0,
                            MenuLayout::net_menu_lit_at};
    start_item.activate = std::move(start);

    MenuItem& exit_item = add(MenuItem("exit", MenuLayout::net_exit));
    exit_item.lit = LitArt{std::string(MenuLayout::net_menu_lit), 1,
                           MenuLayout::net_menu_lit_at};
    exit_item.activate = [this] { back(); };
}

std::string NetMenuScreen::class_name(bool terminator) {
    return terminator ? "TERMINATOR" : "HUMAN";
}

int NetMenuScreen::saved_avatar(const settings::NetMenuSettings& net) {
    return net::DmAvatarTable::resolve(
        net.avatar, net.terminator ? net::DmClass::Terminator
                                   : net::DmClass::Human);
}

std::vector<std::string> NetMenuScreen::class_lines(net::DmClass cls,
                                                    net::DmClassRules rules) {
    std::ostringstream health_text;
    health_text << std::fixed << std::setprecision(0)
                << net::DmProtocol::dos_health << " HEALTH";
    const std::string health = health_text.str();
    const float f = net::DmProtocol::speed_factor(cls, rules);
    const std::string pace =
        f < 1.0f ? trim_decimal(f) + " SPEED" : "FULL SPEED";
    if (cls == net::DmClass::Terminator) {
        return {health, "MACHINE VISION", "NO DETECTOR", pace};
    }
    return {health, "MOTION DETECTOR", pace};
}

std::string NetMenuScreen::master_address(MenuSystem& menu) {
    if (menu.context().master_address) {
        if (std::optional<std::string> address =
                menu.context().master_address()) {
            return *address;
        }
    }
    return menu.settings().net.master;
}

std::string NetMenuScreen::default_name(const settings::MenuSettings& s) {
    for (const std::string* name :
         {&s.net.name, &s.call_sign, &s.player_name}) {
        const std::string clean =
            net::DmProtocol::clean_text(*name, net::DmProtocol::max_name_length);
        if (!clean.empty()) {
            return upper(clean);
        }
    }
    return "PLAYER";
}

std::string NetMenuScreen::player_name() {
    const std::string clean = net::DmProtocol::clean_text(
        field("name").value, net::DmProtocol::max_name_length);
    return clean.empty() ? "PLAYER" : clean;
}

bool NetMenuScreen::takes_text() const {
    const MenuItem* h = highlighted();
    return h != nullptr && fields_.count(h->id()) != 0;
}

bool NetMenuScreen::on_screen_keyboard() const {
    return menu().context().keyboard == KeyboardKind::OnScreen;
}

void NetMenuScreen::back() {
    if (on_screen_keyboard() && takes_text()) {
        highlight = -1;
        return;
    }

    PanelScreen::back();
}

bool NetMenuScreen::intercept(const MenuInput& input) {
    if (highlight != last_highlight_) {
        last_highlight_ = highlight;
        const MenuItem* h = highlighted();
        if (h != nullptr) {
            auto it = fields_.find(h->id());
            if (it != fields_.end()) {
                it->second.fresh = it->second.digits;
            }
        }
    }

    const MenuItem* item = highlighted();
    if (item == nullptr) {
        return false;
    }
    auto found = fields_.find(item->id());
    if (found == fields_.end()) {
        return false;
    }

    // A tap off every item lets the box go (and the on-screen keyboard with
    // it).
    if (input.click && pointer_at()) {
        const retroeng::Vec2 at = *pointer_at();
        const bool on_item =
            std::any_of(items().begin(), items().end(),
                        [&at](const MenuItem& i) {
                            return i.enabled && i.contains(at);
                        });
        if (!on_item) {
            highlight = -1;
            return true;
        }
    }

    TextField& f = found->second;
    bool used = false;
    for (char raw : input.typed) {
        if (f.digits) {
            if (raw < '0' || raw > '9') {
                continue;
            }
            if (f.fresh) {
                f.value.clear();
                f.fresh = false;
            }
            if (static_cast<int>(f.value.size()) < f.max_length) {
                f.value = f.value == "0" ? std::string(1, raw)
                                         : f.value + raw;
            }
            continue;
        }

        char c = f.keep_case ? raw : static_cast<char>(
                                            raw >= 'a' && raw <= 'z'
                                                ? raw - 'a' + 'A'
                                                : raw);
        const bool letter_or_digit =
            (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z');
        const bool punctuation =
            c == ' ' || c == '.' || c == ':' || c == '-' || c == '_' ||
            c == '\'' || c == '!' || c == '?';
        const bool masked = f.mask && c > ' ' && c < 127;
        if (letter_or_digit || punctuation || masked) {
            if (static_cast<int>(f.value.size()) < f.max_length) {
                f.value += c;
            }
            used = used || c == ' ';
        }
    }

    if (input.erase) {
        if (!f.value.empty()) {
            f.value.pop_back();
        }
        f.fresh = false;
        used = true;
    }

    if (used || !input.accept || !on_screen_keyboard()) {
        return used;
    }

    // The on-screen keyboard's Enter / Done: the box lets go (the keyboard
    // closes), then does what Enter does.
    highlight = -1;
    if (item->activate) {
        item->activate();
    }
    return true;
}

void NetMenuScreen::value(MenuPainter& p, const Rect& box, std::string text,
                          bool centred,
                          const std::optional<std::string>& cursor_text,
                          const std::optional<retroeng::Vec4>& colour,
                          hud::TextOrigin origin) {
    const retroeng::Vec4 c = colour.value_or(MenuPainter::text_green);
    std::optional<retroeng::render::BitmapFont>& font =
        p.font(MenuLayout::net_font);
    if (!font) {
        return;
    }

    const float y = static_cast<float>(box.y) +
                    std::floor(static_cast<float>(box.height -
                                                  font->line_height()) /
                               2.0f);
    if (centred && !cursor_text) {
        p.text_in(MenuLayout::net_font, text, box, c, origin);
        return;
    }

    const std::string tail = cursor_text.value_or("");
    while (!text.empty() &&
           font->measure(text + tail) > box.width - 3) {
        text.erase(0, 1);
    }

    const int w = p.text(MenuLayout::net_font, text,
                         static_cast<float>(box.x) + 2.0f, y, c,
                         TextAlign::left, origin);
    if (cursor_text) {
        p.text(MenuLayout::net_font, *cursor_text,
               static_cast<float>(box.x) + 2.0f + static_cast<float>(w), y,
               NetMenuScreen::cursor);
    }
}

void NetMenuScreen::draw_contents(MenuPainter& p) {
    for (const Label& caption : labels_) {
        p.text(MenuLayout::net_font, caption.text,
               static_cast<float>(caption.box.x),
               static_cast<float>(caption.box.y) + 2.0f, NetMenuScreen::label);
    }

    for (const MenuItem& item : items()) {
        auto it = fields_.find(item.id());
        if (it == fields_.end()) {
            continue;
        }

        const TextField& f = it->second;
        if (contains(MenuLayout::net_bottom_box, item.rect)) {
            p.fill(item.rect, field_fill);
        }

        const bool editing = highlighted() == &item &&
                             menu().current() == this;
        const std::string stars =
            f.mask ? std::string(f.value.size(), '*') : f.value;
        std::optional<std::string> editing_cursor;
        if (editing && !(f.digits && f.fresh)) {
            editing_cursor = "_";
        }
        value(p, item.rect, stars, f.centred, editing_cursor, std::nullopt,
              hud::TextOrigin::utf8);
    }

    for (const Shown& shown : shown_) {
        if (contains(MenuLayout::net_bottom_box, shown.box)) {
            p.fill(shown.box, field_fill);
        }
        value(p, shown.box, shown.text(), shown.centred, std::nullopt,
              std::nullopt, hud::TextOrigin::dos);
    }
}

// --- NetHostScreen ---------------------------------------------------------

const formats::NetLevel* NetHostScreen::arena() const {
    if (arena_ < 0 || arena_ >= static_cast<int>(levels_.size())) {
        return nullptr;
    }
    return &levels_[static_cast<std::size_t>(arena_)];
}

net::DmAvatarLook NetHostScreen::avatar() const {
    return net::DmAvatarTable::get(avatar_);
}

std::string NetHostScreen::locked() {
    return field("password").value.empty() ? "N" : "Y";
}

void NetHostScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::NetMenuSettings& net = menu().settings().net;
    levels_ = menu().context().net_levels ? menu().context().net_levels()
                                          : formats::NetLevelList::built_in();
    arena_ = -1;
    for (int i = 0; i < static_cast<int>(levels_.size()); ++i) {
        if (levels_[static_cast<std::size_t>(i)].map == net.arena) {
            arena_ = i;
            break;
        }
    }
    arena_ = std::max(0, arena_);
    skill_ = std::clamp(net.bot_skill, 0, 2);
    avatar_ = saved_avatar(net);
    cheats_ = net.cheats;
    dedicated_ = net.dedicated && !menu().in_game();
    public_ = net.public_game;
    classes_ = net.classes;
    goal_ = net.goal.value_or(
        net::DmSettings::parse_goal(arena() != nullptr ? arena()->goal : ""));

    add_text("name", MenuLayout::net_name, default_name(menu().settings()),
             net::DmProtocol::max_name_length);

    add_choice("skill", MenuLayout::net_skill,
               [this] { return std::to_string(skill_ + 1); },
               [this](int d) { skill_ = (skill_ + d + 3) % 3; });

    show(MenuLayout::net_locked, [this] { return locked(); });

    add_choice(
        "area", MenuLayout::net_area,
        [this] {
            const formats::NetLevel* level = arena();
            return level != nullptr ? upper(level->name) : "NO ARENAS";
        },
        [this](int d) {
            if (!levels_.empty()) {
                arena_ = (arena_ + d + static_cast<int>(levels_.size())) %
                         static_cast<int>(levels_.size());
                from_arena(nullptr);
            }
        });

    add_number("maxplayers", MenuLayout::net_max_players, net.max_players, 0,
               net::DmProtocol::max_peers);
    add_number("time", MenuLayout::net_time, net.time_limit, 0,
               settings::NetMenuSettings::max_time);
    add_choice("goal", MenuLayout::net_goal,
               [this] { return goal_name(goal_); },
               [this](int d) {
                   goal_ = static_cast<net::DmGoal>(
                       (static_cast<int>(goal_) + d + 4) % 4);
               });
    add_number("kills", MenuLayout::net_kills, net.frag_limit, 0,
               settings::NetMenuSettings::max_frags);

    show(MenuLayout::net_score_kill,
         [this] { return score([](const formats::NetLevel& l) {
                     return l.scoring_kill;
                 }); });
    show(MenuLayout::net_score_death,
         [this] { return score([](const formats::NetLevel& l) {
                     return l.scoring_death;
                 }); });
    show(MenuLayout::net_score_hit,
         [this] { return score([](const formats::NetLevel& l) {
                     return l.scoring_hit;
                 }); });

    for (int row = 0; row < 6; ++row) {
        add_number(
            std::string(MenuLayout::net_items_left[static_cast<std::size_t>(
                row)]),
            MenuLayout::net_item(0, row), 0, 0, settings::NetMenuSettings::max_items);
        add_number(
            std::string(MenuLayout::net_items_right[static_cast<std::size_t>(
                row)]),
            MenuLayout::net_item(1, row), 0, 0, settings::NetMenuSettings::max_items);
    }

    add_choice("replenish", MenuLayout::net_replenish,
               [this] { return replenish_ ? "Y" : "N"; },
               [this](int) { replenish_ = !replenish_; });

    // The left box cycles DOS's thirteen avatars.
    MenuItem& pick = add(MenuItem("class", class_area));
    pick.activate = [this] { pick_avatar(1); };
    pick.adjust = [this](int d) { pick_avatar(d); };

    // The message box: BOTS, PORT and what the boxes mean.
    caption(Rect{14, 168, 24, 8}, "BOTS");
    add_number("bots", Rect{40, 167, 18, 9}, net.bots, 0,
               settings::NetMenuSettings::max_bots);
    caption(Rect{70, 168, 24, 8}, "PORT");
    add_number("port", Rect{96, 167, 36, 9}, net.port, 1024, 65535);
    caption(Rect{146, 168, 40, 8}, "CHEATS");
    add_choice("cheats", Rect{188, 167, 13, 9},
               [this] { return cheats_ ? "Y" : "N"; },
               [this](int) { cheats_ = !cheats_; });
    // The port's own: a server with no player of its own.
    caption(Rect{210, 168, 52, 8}, "DEDICATED");
    MenuItem& dedicated =
        add_choice("dedicated", Rect{264, 167, 13, 9},
                   [this] { return dedicated_ ? "Y" : "N"; },
                   [this](int) { dedicated_ = !dedicated_; });
    dedicated.enabled = !menu().in_game();
    // PUBLIC: announced to the master server for the INTERNET lists.
    caption(Rect{14, 182, 32, 8}, "PUBLIC");
    add_choice("public", Rect{48, 181, 13, 9},
               [this] { return public_ ? "Y" : "N"; },
               [this](int) { public_ = !public_; });
    // PASSWORD: joiners prove it (never saved). LOCKED shows it is set.
    caption(Rect{66, 182, 44, 8}, "PASSWORD");
    add_text("password", Rect{116, 181, 60, 9}, "", 32, true, nullptr, true);
    // CLASSES: DOS (equal classes) or BALANCED (the machine slower).
    caption(Rect{184, 182, 40, 8}, "CLASSES");
    add_choice("classes", Rect{229, 181, 52, 9},
               [this] { return net::DmProtocol::rules_name(classes_); },
               [this](int) {
                   classes_ = classes_ == net::DmClassRules::Dos
                                  ? net::DmClassRules::Balanced
                                  : net::DmClassRules::Dos;
               });

    add_start_exit([this] { start_host(); });

    const formats::NetLevel* level = arena();
    from_arena(level != nullptr && net.arena == level->map ? &net : nullptr);
    select("start");
}

void NetHostScreen::pick_avatar(int step) {
    avatar_ = net::DmAvatarTable::step(avatar_, step);
}

std::string NetHostScreen::score(
    const std::function<int(const formats::NetLevel&)>& pick) {
    const formats::NetLevel* level = arena();
    return level != nullptr ? std::to_string(pick(*level)) : std::string();
}

void NetHostScreen::from_arena(const settings::NetMenuSettings* saved) {
    const formats::NetLevel* level = arena();
    if (level == nullptr) {
        return;
    }

    replenish_ = saved != nullptr && saved->replenish
                     ? *saved->replenish
                     : level->replenish;
    for (const char* key : formats::NetLevelList::item_keys()) {
        int n = level->count(key);
        if (saved != nullptr && saved->items) {
            auto it = saved->items->find(key);
            if (it != saved->items->end()) {
                n = it->second;
            }
        }
        field(key).value =
            std::to_string(std::clamp(n, 0, settings::NetMenuSettings::max_items));
    }
}

void NetHostScreen::tick(float seconds) {
    MenuScreen::tick(seconds);
    clock_ += static_cast<double>(seconds);
}

net::DmRunOptions NetHostScreen::options() {
    net::DmRunOptions o;
    const formats::NetLevel* level = arena();
    o.host_map = level != nullptr ? level->map : 605;
    o.port = field("port").number(settings::NetMenuSettings::default_port);
    o.name = player_name();
    o.cls = avatar().cls();
    o.avatar = avatar_;
    o.classes = classes_;
    if (!field("password").value.empty()) {
        o.password = field("password").value;
    }
    o.bots = field("bots").number(0);
    o.bot_skill = skill_;
    o.time_limit_minutes = field("time").number(0);
    o.goal = goal_;
    o.goal_limit = field("kills").number(0);
    o.cheats = cheats_;
    o.max_players =
        field("maxplayers").number(settings::NetMenuSettings::default_max_players);
    o.replenish = replenish_;
    std::map<std::string, int> items;
    for (const char* key : formats::NetLevelList::item_keys()) {
        items[key] = field(key).number(0);
    }
    o.items = std::move(items);
    o.dedicated = dedicated_;
    o.public_game = public_;
    const std::string master = master_address(menu());
    if (!master.empty()) {
        o.master = master;
    }
    return o;
}

void NetHostScreen::start_host() {
    if (arena() == nullptr) {
        menu().show_toast("NO NETWORK ARENAS (NETLEVEL.PRS)");
        return;
    }

    const net::DmRunOptions o = options();
    settings::NetMenuSettings& net = menu().settings().net;
    net.name = o.name;
    net.terminator = avatar().machine();
    net.avatar = avatar_;
    net.arena = o.host_map.value_or(0);
    net.max_players =
        o.max_players.value_or(settings::NetMenuSettings::default_max_players);
    net.time_limit = o.time_limit_minutes;
    net.frag_limit = o.goal_limit.value_or(0);
    net.goal = goal_;
    net.cheats = cheats_;
    net.classes = classes_;
    net.bots = o.bots;
    net.bot_skill = o.bot_skill;
    net.port = o.port;
    net.replenish = replenish_;
    net.items = o.items.value_or(std::map<std::string, int>{});
    net.public_game = public_;
    if (!menu().in_game()) {
        net.dedicated = dedicated_;
    }

    menu().changed();
    if (public_ && !settings::NetMenuSettings::master_set(master_address(menu()))) {
        menu().show_toast("PUBLIC: NO MASTER SERVER SET (SETTINGS OR MASTERS.TXT)");
        return;
    }

    if (dedicated_) {
        std::string why;
        std::unique_ptr<net::DmDedicated> server =
            menu().actions().start_dedicated(o, why);
        if (!server) {
            menu().show_toast(
                upper(why.empty() ? "THE SERVER DID NOT START" : why));
            return;
        }

        menu().push(new ServerStatusScreen(std::move(server)));
        return;
    }

    if (std::optional<std::string> error =
            menu().actions().start_net_game(o)) {
        menu().show_toast(upper(*error));
        return;
    }

    menu().close();
}

void NetHostScreen::draw_contents(MenuPainter& p) {
    NetMenuScreen::draw_contents(p);

    // The left box: DOS's chosen avatar turning, its name, and the class it
    // plays under CLASSES.
    const Rect box = MenuLayout::net_left_box;
    const net::DmAvatarLook look = avatar();
    p.text_in(MenuLayout::net_font, "PLAY AS",
              Rect{box.x, box.y + 3, box.width, 9}, NetMenuScreen::label);
    p.text_in(MenuLayout::net_font, "< " + look.name() + " >",
              Rect{box.x, box.y + 11, box.width, 9}, MenuPainter::text_green);
    p.avatars().draw(look.number, p.frame().canvas(avatar_area),
                     clock_);
    // The class's name under the avatar; its lines follow, 7 apart.
    const int class_line = MenuLayout::net_left_box.y + 74;
    p.text_in(MenuLayout::net_font, class_name(look.machine()),
              Rect{box.x, class_line, box.width, 9}, MenuPainter::text_green);
    const std::vector<std::string> lines = class_lines(look.cls(), classes_);
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        p.text_in(MenuLayout::net_font, lines[static_cast<std::size_t>(i)],
                  Rect{box.x, class_line + 9 + 7 * i, box.width, 9},
                  NetMenuScreen::hint);
    }
}

// --- NetJoinScreen ---------------------------------------------------------

void NetJoinScreen::opened() {
    if (!items().empty()) {
        return;
    }

    settings::NetMenuSettings& net = menu().settings().net;
    avatar_ = saved_avatar(net);
    master_address_ = master_address(menu());

    add_text("name", MenuLayout::net_name, default_name(menu().settings()),
             net::DmProtocol::max_name_length);
    show(MenuLayout::net_area, [this] {
        std::optional<JoinRow> game = chosen();
        return game ? arena_name(*game) : std::string();
    });
    show(MenuLayout::net_max_players, [this] {
        std::optional<JoinRow> game = chosen();
        return game && game->max > 0 ? std::to_string(game->max)
                                     : std::string();
    });
    show(MenuLayout::net_locked, [this] { return locked(); });

    MenuItem& tab_lan = add(MenuItem("tablan", lan_tab));
    tab_lan.activate = [this] { show_tab(false); };
    MenuItem& tab_internet = add(MenuItem("tabinternet", internet_tab));
    tab_internet.activate = [this] { show_tab(true); };

    for (int i = 0; i < rows; ++i) {
        MenuItem& item = add(MenuItem("game" + std::to_string(i), row(i)));
        item.enabled = false;
        item.activate = [this, i] { join(scroll_ + i); };
    }

    caption(Rect{14, 168, 40, 8}, "ADDRESS");
    add_text("address", Rect{56, 167, 124, 9}, net.address, 40, true,
             [this] { join_address(); });
    caption(Rect{185, 168, 40, 8}, "PLAY AS");
    // PLAY AS cycles DOS's thirteen avatars (the class is the avatar's).
    add_choice("class", Rect{227, 167, 84, 9},
               [this] { return net::DmAvatarTable::get(avatar_).name(); },
               [this](int d) {
                   avatar_ = net::DmAvatarTable::step(avatar_, d);
               });
    // The password is kept for this screen only (never in the settings
    // file).
    caption(Rect{14, 182, 44, 8}, "PASSWORD");
    add_text("password", Rect{60, 181, 52, 9}, "", 32, true,
             [this] { join_address(); }, true);

    add_start_exit([this] { join_address(); });
    // A touch screen opens with no box in use: the on-screen keyboard waits
    // for a tap on one.
    if (menu().context().keyboard == KeyboardKind::OnScreen) {
        highlight = -1;
    } else {
        select("address");
    }

    if (!browser_tried_) {
        browser_tried_ = true;
        if (menu().context().lan_browser) {
            browser_ = menu().context().lan_browser();
        }
    }

    status_ = browser_ == nullptr ? "LAN DISCOVERY UNAVAILABLE - TYPE AN ADDRESS"
                                  : "SCANNING NETWORK";
}

void NetJoinScreen::closed() {
    if (browser_) {
        browser_->dispose();
        browser_.reset();
    }
    if (master_) {
        master_->dispose();
        master_.reset();
    }
}

const std::vector<JoinRow>& NetJoinScreen::games() const {
    return internet_tab_ ? internet_ : lan_;
}

std::string NetJoinScreen::locked() {
    std::optional<JoinRow> game = chosen();
    if (!game) {
        return "";
    }
    return game->password ? "Y" : "N";
}

void NetJoinScreen::show_tab(bool internet) {
    if (internet && internet_tab_) {
        if (master_) {
            master_->refresh();
        }
        return;
    }

    internet_tab_ = internet;
    scroll_ = 0;
    if (internet && !master_tried_) {
        master_tried_ = true;
        if (settings::NetMenuSettings::master_set(master_address_)) {
            if (menu().context().master_browser) {
                master_ = menu().context().master_browser(master_address_);
            }
        } else {
            menu().show_toast(
                "SET NET.MASTER IN THE SETTINGS OR A MASTERS.TXT BESIDE THE "
                "GAME");
        }
    }

    update_rows();
    update_status();
}

std::string NetJoinScreen::arena_name(const JoinRow& g) {
    std::optional<int> map = formats::NetLevelList::parse_map_name(g.map);
    if (map) {
        const std::vector<formats::NetLevel> levels =
            menu().context().net_levels ? menu().context().net_levels()
                                        : formats::NetLevelList::built_in();
        for (const formats::NetLevel& level : levels) {
            if (level.map == *map) {
                return upper(level.name);
            }
        }
    }
    return g.map;
}

std::optional<JoinRow> NetJoinScreen::chosen() {
    const std::vector<JoinRow>& list = games();
    if (const MenuItem* h = highlighted(); h != nullptr) {
        const std::string& id = h->id();
        if (id.rfind("game", 0) == 0) {
            int i = 0;
            bool digits = !id.empty();
            for (std::size_t k = 4; k < id.size(); ++k) {
                if (id[k] < '0' || id[k] > '9') {
                    digits = false;
                    break;
                }
                i = i * 10 + (id[k] - '0');
            }
            if (digits && scroll_ + i < static_cast<int>(list.size())) {
                return list[static_cast<std::size_t>(scroll_ + i)];
            }
        }
    }

    std::string address = field("address").value;
    while (!address.empty() &&
           (address.back() == ' ' || address.back() == '\t')) {
        address.pop_back();
    }
    std::size_t first = address.find_first_not_of(" \t");
    if (first != std::string::npos) {
        address.erase(0, first);
    } else {
        address.clear();
    }
    for (const JoinRow& g : list) {
        if (g.endpoint() == address || g.address.text() == address) {
            return g;
        }
    }
    return std::nullopt;
}

void NetJoinScreen::tick(float seconds) {
    clock_ += static_cast<double>(seconds);
    bool changed = false;
    if (browser_ && browser_->poll(clock_)) {
        lan_.clear();
        for (const net::LanGame& g : net::DmLan::games(*browser_)) {
            JoinRow row;
            row.name = g.name;
            row.map = g.map;
            row.players = g.players;
            row.max = g.max;
            row.bots = g.bots;
            row.password = g.password;
            row.address = g.address;
            row.port = g.port;
            lan_.push_back(std::move(row));
        }
        changed = true;
    }

    if (master_ && master_->poll(clock_)) {
        internet_.clear();
        for (const retroeng::net::master::BrowsedServer& s :
             master_->servers()) {
            JoinRow row;
            row.name = s.info.name;
            row.map = s.info.map;
            row.players = s.info.players;
            row.max = s.info.max_players;
            row.bots = s.info.bots;
            row.password = s.info.password;
            row.ping_ms = s.ping_ms;
            row.address = s.address.address;
            row.port = s.address.port;
            row.via_master = true;
            row.nat = s.nat();
            internet_.push_back(std::move(row));
        }
        changed = true;
    }

    if (changed) {
        update_rows();
    }

    if (!menu().context().net_connecting ||
        !menu().context().net_connecting()) {
        update_status();
    }
}

void NetJoinScreen::update_rows() {
    const int count = static_cast<int>(games().size());
    scroll_ = std::clamp(scroll_, 0, std::max(0, count - rows));
    for (int i = 0; i < rows; ++i) {
        MenuItem* item = find("game" + std::to_string(i));
        if (item != nullptr) {
            item->enabled = scroll_ + i < count;
        }
    }

    if (const MenuItem* h = highlighted();
        h != nullptr && !h->enabled) {
        select(internet_tab_ ? "tabinternet" : "tablan");
    }
}

void NetJoinScreen::update_status() {
    if (!internet_tab_) {
        if (!browser_) {
            status_ = "LAN DISCOVERY UNAVAILABLE - TYPE AN ADDRESS";
        } else if (lan_.empty()) {
            status_ = "SCANNING NETWORK";
        } else {
            status_ = std::to_string(lan_.size()) + " GAME" +
                      (lan_.size() == 1 ? "" : "S") + " FOUND";
        }
        return;
    }

    if (!master_) {
        status_ = settings::NetMenuSettings::master_set(master_address_)
                      ? "THE MASTER SERVER'S ADDRESS IS NOT VALID"
                      : "NO MASTER SERVER SET";
        return;
    }

    using retroeng::net::master::MasterBrowserState;
    switch (master_->state()) {
        case MasterBrowserState::Resolving:
            status_ = "LOOKING UP THE MASTER SERVER";
            break;
        case MasterBrowserState::Querying:
            status_ = "ASKING THE MASTER SERVER";
            break;
        case MasterBrowserState::NoAnswer:
            status_ = "NO ANSWER FROM THE MASTER SERVER";
            break;
        case MasterBrowserState::Unreachable:
            status_ = "THE MASTER SERVER DOES NOT RESOLVE";
            break;
        default:
            status_ = std::to_string(internet_.size()) + " GAME" +
                      (internet_.size() == 1 ? "" : "S") +
                      " ON THE MASTER SERVER";
            break;
    }
}

bool NetJoinScreen::intercept(const MenuInput& input) {
    // Wheel and dragged rows over the games.
    const Rect list{row(0).x, row(0).y, row(0).width,
                    row(rows - 1).bottom() - row(0).y};
    if (rows_scroll_.update(input, pointer_at(), scroll_,
                            static_cast<int>(games().size()), list, Rect{})) {
        return true;
    }

    if (const MenuItem* h = highlighted(); h != nullptr) {
        const std::string& id = h->id();
        if (id.rfind("game", 0) == 0) {
            int row_index = 0;
            bool digits = true;
            for (std::size_t k = 4; k < id.size(); ++k) {
                if (id[k] < '0' || id[k] > '9') {
                    digits = false;
                    break;
                }
                row_index = row_index * 10 + (id[k] - '0');
            }
            if (digits) {
                const int count = static_cast<int>(games().size());
                if (input.down && row_index == rows - 1 &&
                    scroll_ + rows < count) {
                    ++scroll_;
                    return true;
                }
                if (input.up && row_index == 0 && scroll_ > 0) {
                    --scroll_;
                    return true;
                }
            }
        }
    }

    return NetMenuScreen::intercept(input);
}

void NetJoinScreen::join(int index) {
    const std::vector<JoinRow>& list = games();
    if (index < static_cast<int>(list.size())) {
        const JoinRow g = list[static_cast<std::size_t>(index)];
        field("address").value = g.endpoint();
        if (g.password && field("password").value.empty()) {
            select("password");
            menu().show_toast("THIS GAME NEEDS A PASSWORD");
            return;
        }
        connect(g.address.text(), g.port, g.via_master);
    }
}

void NetJoinScreen::join_address() {
    std::string a = field("address").value;
    std::size_t first = a.find_first_not_of(" \t");
    std::size_t last = a.find_last_not_of(" \t");
    a = first == std::string::npos ? std::string()
                                   : a.substr(first, last - first + 1);
    if (a.empty()) {
        menu().show_toast("TYPE AN ADDRESS OR PICK A GAME");
        return;
    }

    std::string host = a;
    int port = net::DmProtocol::default_port;
    const std::size_t colon = a.rfind(':');
    if (colon != std::string::npos && colon > 0) {
        const std::string port_text = a.substr(colon + 1);
        int parsed = 0;
        bool digits = !port_text.empty();
        for (char c : port_text) {
            if (c < '0' || c > '9') {
                digits = false;
                break;
            }
            parsed = parsed * 10 + (c - '0');
            if (parsed > 65535) {
                digits = false;
                break;
            }
        }
        if (!digits || parsed < 1 || parsed > 65535) {
            menu().show_toast("THE PORT MUST BE 1-65535");
            return;
        }
        port = parsed;
        host = a.substr(0, colon);
    }

    // A typed address of a game on the INTERNET list joins as the list does.
    bool listed = false;
    for (const JoinRow& g : internet_) {
        if (g.port == port && g.address.text() == host) {
            listed = true;
            break;
        }
    }
    connect(host, port, listed);
}

void NetJoinScreen::connect(std::string host, int port, bool via_master) {
    if (menu().context().net_connecting &&
        menu().context().net_connecting()) {
        return;
    }

    settings::NetMenuSettings& net = menu().settings().net;
    net.name = player_name();
    net.terminator = net::DmAvatarTable::get(avatar_).machine();
    net.avatar = avatar_;
    std::string address = field("address").value;
    std::size_t first = address.find_first_not_of(" \t");
    std::size_t last = address.find_last_not_of(" \t");
    net.address = first == std::string::npos
                      ? std::string()
                      : address.substr(first, last - first + 1);
    menu().changed();

    net::DmRunOptions o;
    o.join_host = host;
    o.port = port;
    o.name = net.name;
    o.cls = net::DmAvatarTable::get(avatar_).cls();
    o.avatar = avatar_;
    if (!field("password").value.empty()) {
        o.password = field("password").value;
    }
    if (via_master) {
        o.master = master_address_;
        o.introduce = true;
    }

    if (std::optional<std::string> error =
            menu().actions().start_net_game(o)) {
        status_ = upper(*error);
        menu().show_toast(status_);
        return;
    }

    status_ = upper("CONNECTING TO " + host + ":" + std::to_string(port) +
                    (via_master ? " VIA THE MASTER" : ""));
}

void NetJoinScreen::back() {
    if (menu().context().net_connecting &&
        menu().context().net_connecting()) {
        menu().actions().stop_net_game();
        update_status();
        return;
    }

    NetMenuScreen::back();
}

void NetJoinScreen::tab(MenuPainter& p, const Rect& box, std::string_view text,
                        bool on) {
    p.fill(box, on ? field_fill
                   : retroeng::Vec4{0.08f, 0.1f, 0.1f, 1.0f});
    if (on) {
        p.fill(Rect{box.x, box.bottom() - 1, box.width, 1}, cursor);
    }

    p.text_in(MenuLayout::net_font, std::string(text), box,
              on ? MenuPainter::text_green : hint);
}

void NetJoinScreen::lock(MenuPainter& p, int x, int y) {
    const retroeng::Vec4& c = cursor;
    p.fill(Rect{x + 1, y, 3, 1}, c);
    p.fill(Rect{x, y + 1, 1, 2}, c);
    p.fill(Rect{x + 4, y + 1, 1, 2}, c);
    p.fill(Rect{x, y + 3, 5, 4}, c);
    p.fill(Rect{x + 2, y + 4, 1, 2}, field_fill);
}

void NetJoinScreen::draw_contents(MenuPainter& p) {
    NetMenuScreen::draw_contents(p);

    tab(p, lan_tab, "LAN", !internet_tab_);
    tab(p, internet_tab, "INTERNET", internet_tab_);

    const std::vector<JoinRow>& list = games();
    for (int i = 0; i < rows && scroll_ + i < static_cast<int>(list.size());
         ++i) {
        const JoinRow& g = list[static_cast<std::size_t>(scroll_ + i)];
        const Rect r = row(i);
        std::string right;
        if (g.via_master) {
            right = g.ping_ms ? std::to_string(std::min(*g.ping_ms, 999)) + "MS"
                              : "---";
        }
        int right_width = 0;
        if (!right.empty()) {
            if (std::optional<retroeng::render::BitmapFont>& font =
                    p.font(MenuLayout::net_font)) {
                right_width = font->measure(right) + 3;
            }
        }
        const int lock_width = g.password ? 8 : 0;
        value(p, Rect{r.x, r.y, r.width - lock_width, 8}, upper(g.name),
              false, std::nullopt, std::nullopt, hud::TextOrigin::utf8);
        if (g.password) {
            lock(p, r.right() - 7, r.y + 1);
        }

        // Map, players and bots, shortened (no MAP., then B for BOTS) to
        // leave room for the ping.
        const std::string players =
            std::to_string(g.players) +
            (g.max > 0 ? "/" + std::to_string(g.max) : "");
        const int space = r.width - right_width - 3;
        std::string who = g.map + " " + players +
                          (g.bots > 0 ? " +" + std::to_string(g.bots) + " BOTS"
                                      : "");
        const std::string map = g.map.rfind("MAP.", 0) == 0 ? g.map.substr(4)
                                                           : g.map;
        for (const std::string& shorter :
             {map + " " + players +
                  (g.bots > 0 ? " +" + std::to_string(g.bots) + " BOTS" : ""),
              map + " " + players +
                  (g.bots > 0 ? " +" + std::to_string(g.bots) + "B" : "")}) {
            std::optional<retroeng::render::BitmapFont>& font =
                p.font(MenuLayout::net_font);
            if (!font || font->measure(who) <= space) {
                break;
            }
            who = shorter;
        }

        value(p, Rect{r.x, r.y + 8, r.width - right_width, 8}, who, false,
              std::nullopt, hint, hud::TextOrigin::utf8);
        if (!right.empty()) {
            p.text(MenuLayout::net_font, right,
                   static_cast<float>(r.right()) - 2.0f,
                   static_cast<float>(r.y) + 8.0f,
                   g.ping_ms ? MenuPainter::text_green : hint,
                   TextAlign::right);
        }
    }

    if (scroll_ > 0) {
        p.text(MenuLayout::net_font, "^",
               static_cast<float>(MenuLayout::net_left_box.right()) - 4.0f,
               static_cast<float>(row(0).y), cursor, TextAlign::right);
    }

    if (scroll_ + rows < static_cast<int>(list.size())) {
        p.text(MenuLayout::net_font, "V",
               static_cast<float>(MenuLayout::net_left_box.right()) - 4.0f,
               static_cast<float>(row(rows - 1).y) + 8.0f, cursor,
               TextAlign::right);
    }

    // NETSCAN1 at the foot of the box: the bar fills over each probe,
    // APPS. FOUND counts.
    const LayoutPoint at_ = MenuLayout::net_scan_at;
    if (p.image(MenuLayout::net_scan_image, MenuLayout::menu_palette,
                at_.x, at_.y)) {
        const LayoutPoint bar{at_.x + MenuLayout::net_scan_bar_at.x,
                              at_.y + MenuLayout::net_scan_bar_at.y};
        p.cel(MenuLayout::net_scan_bar, 1, bar);
        const bool scanned = internet_tab_ ? master_ != nullptr
                                           : browser_ != nullptr;
        if (scanned) {
            const double period =
                internet_tab_
                    ? retroeng::net::master::MasterBrowser::ping_seconds
                    : retroeng::net::DiscoveryBrowser::probe_interval_seconds;
            const float phase =
                static_cast<float>(std::fmod(clock_, period) / period);
            p.cel(MenuLayout::net_scan_bar, 0, bar,
                  static_cast<int>(99.0f * phase));
        }

        const Rect found = MenuLayout::net_scan_found;
        p.text_in(MenuLayout::net_font, std::to_string(list.size()),
                  Rect{at_.x + found.x, at_.y + found.y, found.width,
                       found.height},
                  MenuPainter::text_green);
    }

    // The status after the PASSWORD box, to the panel's right edge.
    constexpr float status_width = 195.0f;
    std::string status = status_;
    if (std::optional<retroeng::render::BitmapFont>& font =
            p.font(MenuLayout::net_font)) {
        while (status.size() > 1 && font->measure(status) > status_width) {
            status.pop_back();
        }
    }

    p.text(MenuLayout::net_font, status, 115.0f, 184.0f, hint);
}

}  // namespace skynet::menu
