// Port of SkyNet.Game/Menu/ModsScreen.cs.

#include "ui/menu/mods_screen.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

#include "retroeng/core/mod_order.h"
#include "core/look.h"
#include "assets/mods/mod_rules.h"
#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/menu_system.h"

namespace skynet::menu {

namespace {

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(
            std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

bool same_name(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ac = static_cast<unsigned char>(a[i]);
        const unsigned char bc = static_cast<unsigned char>(b[i]);
        if (std::tolower(ac) != std::tolower(bc)) {
            return false;
        }
    }
    return true;
}

bool is_system(const retroeng::ModEntry& mod) {
    return mod.kind == retroeng::ModKind::System;
}

/// The screen's rows (retroeng::ModOrder::rows), copied: the list is read again
/// while they are shown.
std::vector<retroeng::ModEntry> rows_of(const std::vector<std::string>& enabled,
                                        const std::vector<retroeng::ModEntry>& found) {
    std::vector<retroeng::ModEntry> rows;
    for (const retroeng::ModEntry* mod : retroeng::ModOrder::rows(enabled, found)) {
        rows.push_back(*mod);
    }
    return rows;
}

/// A returned string with trailing spaces cut.
std::string trim_end(std::string text) {
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    return text;
}

}  // namespace

ModsScreen::ModsScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

const retroeng::ModEntry* ModsScreen::selected_mod() const {
    if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) {
        return nullptr;
    }
    return &rows_[static_cast<std::size_t>(selected_)];
}

bool ModsScreen::is_on(const retroeng::ModEntry& m) const {
    if (is_system(m)) {
        return true;
    }
    for (const std::string& name : menu().settings().mods) {
        if (same_name(name, m.name)) {
            return true;
        }
    }
    return false;
}

void ModsScreen::opened() {
    if (!items().empty()) {
        return;
    }

    found_ = menu().context().mod_list ? menu().context().mod_list()
                                       : std::vector<retroeng::ModEntry>{};
    rows_ = rows_of(menu().settings().mods, found_);
    for (int i = 0; i < std::min(visible_rows, static_cast<int>(rows_.size()));
         ++i) {
        const int slot_index = i;
        const retroeng::render::Rect rect = row_rect(i);
        MenuItem& item =
            add(MenuItem("row" + std::to_string(i), at(rect)));
        item.activate = [this, slot_index] { toggle(top_ + slot_index); };
        item.click_at = [this, slot_index, rect](float t) {
            select(top_ + slot_index, true);
            if (t * static_cast<float>(rect.width) <
                static_cast<float>(toggle_width + 2)) {
                toggle(selected_);
            }
        };
    }

    {
        MenuItem& item = add(MenuItem("up", at(up_rect)));
        item.activate = [this] { move(true); };
    }
    {
        MenuItem& item = add(MenuItem("down", at(down_rect)));
        item.activate = [this] { move(false); };
    }
    if (menu().context().generate_hires) {
        MenuItem& item = add(MenuItem("generate", at(generate_rect)));
        item.activate = [this] { ask_generate(); };
    }
    {
        MenuItem& item = add(MenuItem("exit", at(exit_rect)));
        item.lit = lit(std::string(MenuLayout::options_lit),
                       LayoutPoint{exit_rect.x - MenuLayout::options_exit.x +
                                       MenuLayout::options_lit_at.x,
                                   exit_rect.y - MenuLayout::options_exit.y +
                                       MenuLayout::options_lit_at.y},
                       11);
        item.activate = [this] { back(); };
    }
    highlight = rows_.empty() ? static_cast<int>(items().size()) - 1 : 0;
}

void ModsScreen::back() {
    if (job_) {
        job_->cancel();
        return;
    }
    menu().pop();
}

void ModsScreen::ask_generate() {
    if (!job_ && menu().context().generate_hires) {
        menu().push(new GenerateBox([this] {
            job_note_.reset();
            if (menu().context().generate_hires) {
                job_ = menu().context().generate_hires();
            }
        }));
    }
}

void ModsScreen::tick(float seconds) {
    (void)seconds;
    if (!job_ || job_->state() == MenuJobState::Running) {
        return;
    }

    const MenuJobState state = job_->state();
    job_note_ = job_->status();
    const std::string made_name = job_->mod_name();
    job_.reset();
    if (state != MenuJobState::Done) {
        menu().show_toast(state == MenuJobState::Cancelled
                              ? "CANCELLED"
                              : "HI-RES TEXTURES FAILED");
        return;
    }

    found_ = menu().context().mod_list ? menu().context().mod_list()
                                       : std::vector<retroeng::ModEntry>{};
    const retroeng::ModEntry* made = nullptr;
    for (const retroeng::ModEntry& m : found_) {
        if (same_name(m.name, made_name)) {
            made = &m;
            break;
        }
    }

    if (made != nullptr && !is_on(*made)) {
        retroeng::ModOrder::enable(menu().settings().mods, made->name, found_);
    }

    rows_ = rows_of(menu().settings().mods, found_);
    rebuild_rows();
    if (made != nullptr) {
        reorder(*made);
    }

    menu().show_toast("HI-RES TEXTURES READY");
}

void ModsScreen::rebuild_rows() {
    std::string lit;
    if (const MenuItem* h = highlighted()) {
        lit = h->id();
    }

    int shown = 0;
    for (const MenuItem& item : items()) {
        if (slot(&item) >= 0) {
            ++shown;
        }
    }
    const int want = std::min(visible_rows, static_cast<int>(rows_.size()));
    for (int i = shown; i < want; ++i) {
        const int slot_index = i;
        const retroeng::render::Rect rect = row_rect(i);
        MenuItem item("row" + std::to_string(i), at(rect));
        item.activate = [this, slot_index] { toggle(top_ + slot_index); };
        item.click_at = [this, slot_index, rect](float t) {
            select(top_ + slot_index, true);
            if (t * static_cast<float>(rect.width) <
                static_cast<float>(toggle_width + 2)) {
                toggle(selected_);
            }
        };
        items().insert(items().begin() + i, std::move(item));
    }

    if (!lit.empty()) {
        MenuScreen::select(lit);
    }
}

int ModsScreen::slot(const MenuItem* item) {
    if (item == nullptr) {
        return -1;
    }
    const std::string& id = item->id();
    if (id.rfind("row", 0) != 0) {
        return -1;
    }
    return std::atoi(id.c_str() + 3);
}

void ModsScreen::sync() {
    const int row_slot = slot(highlighted());
    if (row_slot >= 0) {
        selected_ = std::min(top_ + row_slot,
                             static_cast<int>(rows_.size()) - 1);
    }
}

void ModsScreen::select(int row, bool scroll) {
    const int count = static_cast<int>(rows_.size());
    selected_ = std::clamp(row, 0, std::max(0, count - 1));
    if (scroll) {
        const int max_top = std::max(0, count - visible_rows);
        if (selected_ <= top_) {
            top_ = std::max(0, selected_ - 1);
        } else if (selected_ >= top_ + visible_rows - 1) {
            top_ = std::min(max_top, selected_ - visible_rows + 2);
        }
        top_ = std::clamp(top_, 0, max_top);
    }

    if (slot(highlighted()) >= 0) {
        MenuScreen::select("row" + std::to_string(selected_ - top_));
    }
}

bool ModsScreen::intercept(const MenuInput& input) {
    sync();
    if (scroll_.update(input, pointer_at(), top_,
                       static_cast<int>(rows_.size()), at(list_rect),
                       at(track_rect))) {
        scrolled();
        return true;
    }

    if (input.pointer) {
        return false;
    }

    const MenuItem* h = highlighted();
    if (input.left && h != nullptr && (h->id() == "up" || h->id() == "down") &&
        !rows_.empty()) {
        // Back from the buttons to the mod they move.
        highlight = 0;
        select(selected_, true);
        return true;
    }

    if (slot(h) < 0 || !(input.up || input.down)) {
        return false;
    }

    const int next = selected_ + (input.down ? 1 : -1);
    if (next < 0 || next >= static_cast<int>(rows_.size())) {
        return false;
    }

    select(next, true);
    return true;
}

void ModsScreen::scrolled() {
    selected_ = std::clamp(
        selected_, top_,
        std::min(static_cast<int>(rows_.size()), top_ + visible_rows) - 1);
    if (slot(highlighted()) >= 0) {
        MenuScreen::select("row" + std::to_string(selected_ - top_));
    }
}

void ModsScreen::toggle(int row) {
    if (row < 0 || row >= static_cast<int>(rows_.size())) {
        return;
    }

    retroeng::ModEntry mod = rows_[static_cast<std::size_t>(row)];
    if (is_system(mod)) {
        menu().show_toast("SYSTEM MODS ARE ALWAYS ON");
        return;
    }

    std::vector<std::string>& enabled = menu().settings().mods;
    if (is_on(mod)) {
        retroeng::ModOrder::disable(enabled, mod.name);
    } else {
        retroeng::ModOrder::enable(enabled, mod.name, found_);
    }
    reorder(mod);
}

void ModsScreen::move(bool up) {
    const retroeng::ModEntry* selected = selected_mod();
    if (selected == nullptr) {
        return;
    }

    retroeng::ModEntry mod = *selected;
    if (is_system(mod)) {
        menu().show_toast("SYSTEM MODS LOAD FIRST");
        return;
    }
    if (!is_on(mod)) {
        menu().show_toast("TURN THE MOD ON FIRST");
        return;
    }

    const retroeng::ModStep step =
        up ? retroeng::ModStep::Later : retroeng::ModStep::Earlier;
    if (retroeng::ModOrder::move(menu().settings().mods, mod.name, step,
                                 found_)) {
        reorder(mod);
    }
}

void ModsScreen::reorder(const retroeng::ModEntry& mod) {
    rows_ = rows_of(menu().settings().mods, found_);
    int index = -1;
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (same_name(rows_[static_cast<std::size_t>(i)].name, mod.name)) {
            index = i;
            break;
        }
    }
    select(index, true);
    changed_ = true;
    menu().changed();
}

std::optional<std::string> ModsScreen::note() const {
    if (job_) {
        return job_->status();
    }
    if (job_note_) {
        return job_note_;
    }
    if (menu().context().mods_override) {
        return std::string(override_note);
    }
    if (changed_ && menu().in_game()) {
        return std::string(in_game_note);
    }
    return std::nullopt;
}

std::string ModsScreen::kind(const retroeng::ModEntry& m) {
    if (is_system(m)) {
        return "SYSTEM";
    }
    const bool folder = m.source.folder.has_value();
    const bool zip = !m.source.archives.empty();
    if (folder && zip) {
        return "ZIP+DIR";
    }
    return zip ? "ZIP" : "DIR";
}

std::string ModsScreen::carries_line(const retroeng::ModEntry& m) {
    if (is_system(m)) {
        return "THE MAPS BAKED FROM THE GAME DATA";
    }

    std::vector<std::string> parts;
    if (mods::carries(m, mods::Carry::Textures)) {
        parts.push_back("TEXTURES");
    }
    if (mods::carries(m, mods::Carry::Models)) {
        parts.push_back("MODELS");
    }
    if (mods::carries(m, mods::Carry::Tables)) {
        parts.push_back("TABLES");
    }

    if (parts.empty()) {
        return "CARRIES NOTHING THE GAME READS";
    }
    std::string out = "CARRIES ";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += parts[i];
    }
    return out;
}

std::vector<std::string> ModsScreen::wrap(retroeng::render::BitmapFont& font,
                                          std::string_view text, int width) {
    std::vector<std::string> lines;
    std::string current;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t space = text.find(' ', at);
        const std::size_t end = space == std::string_view::npos ? text.size()
                                                                : space;
        const std::string word(text.substr(at, end - at));
        at = end + 1;
        if (word.empty()) {
            continue;
        }

        const std::string next =
            current.empty() ? word : current + " " + word;
        if (font.measure(next) <= static_cast<float>(width)) {
            current = next;
            continue;
        }

        if (!current.empty()) {
            lines.push_back(current);
        }
        current = word;
        while (current.size() > 1 &&
               font.measure(current) > static_cast<float>(width)) {
            current.pop_back();
        }
    }

    if (!current.empty()) {
        lines.push_back(current);
    }
    return lines;
}

std::string ModsScreen::fit(MenuPainter& p, std::string text, int width) {
    std::optional<retroeng::render::BitmapFont>& font = p.font(DosDialog::font);
    if (!font || font->measure(text) <= static_cast<float>(width)) {
        return text;
    }

    while (text.size() > 1 &&
           font->measure(text + "...") > static_cast<float>(width)) {
        text.pop_back();
    }
    return trim_end(text) + "...";
}

void ModsScreen::draw_info(MenuPainter& p) {
    const retroeng::render::Rect box = at(info_rect);
    DosDialog::box(p, box);
    std::optional<retroeng::render::BitmapFont>& font = p.font(DosDialog::font);
    const retroeng::ModEntry* mod = selected_mod();
    if (mod == nullptr || !font) {
        return;
    }

    const float x = static_cast<float>(box.x) + 4.0f;
    const int width = box.width - 8;
    const int line = font->line_height() + 2;
    float y = static_cast<float>(box.y) + 3.0f;
    const float last = static_cast<float>(box.bottom() - 3 - line);
    std::string title = upper(mod->title());
    if (mod->manifest && mod->manifest->version) {
        std::string version = upper(*mod->manifest->version);
        if (!version.empty() && version[0] == 'V') {
            version.erase(version.begin());
        }
        title += "  V" + version;
    }
    if (is_system(*mod)) {
        title += "  (SYSTEM)";
    }
    p.text(DosDialog::font, fit(p, title, width), x, y, MenuPainter::text_green,
           retroeng::render::TextAlign::left, hud::TextOrigin::utf8);
    y += static_cast<float>(line);
    if (mod->manifest && mod->manifest->author) {
        p.text(DosDialog::font, fit(p, "BY " + upper(*mod->manifest->author), width),
               x, y, MenuPainter::text_pale, retroeng::render::TextAlign::left, hud::TextOrigin::utf8);
        y += static_cast<float>(line);
    }

    const std::string text =
        mod->problem
            ? *mod->problem
            : (mod->manifest && mod->manifest->description ? *mod->manifest->description
                                                   : std::string());
    const retroeng::Vec4 colour =
        mod->problem ? DosDialog::pending : MenuPainter::text_pale;
    const std::vector<std::string> lines =
        wrap(*font, upper(text), width);
    const int room = std::max(
        0, static_cast<int>((last - y) / static_cast<float>(line)));
    for (int i = 0; i < std::min(room, static_cast<int>(lines.size())); ++i) {
        std::string shown = lines[static_cast<std::size_t>(i)];
        if (i == room - 1 && static_cast<int>(lines.size()) > room) {
            shown = fit(p, shown + " ...", width);
        }
        p.text(DosDialog::font, shown, x, y, colour, retroeng::render::TextAlign::left, hud::TextOrigin::utf8);
        y += static_cast<float>(line);
    }

    p.text(DosDialog::font, carries_line(*mod), x, last,
           is_system(*mod) ? DosDialog::greyed : MenuPainter::text_green);
}

void ModsScreen::draw(MenuPainter& p) {
    sync();
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, "MODS",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    DosDialog::box(p, at(list_rect));
    if (rows_.empty()) {
        p.text_in(DosDialog::font, "NO MODS IN THE MODS FOLDER", at(row_rect(2)),
                  DosDialog::greyed);
    }

    for (int i = 0;
         i < std::min(visible_rows, static_cast<int>(rows_.size()) - top_);
         ++i) {
        const retroeng::ModEntry& mod =
            rows_[static_cast<std::size_t>(top_ + i)];
        const retroeng::render::Rect row = at(row_rect(i));
        const bool on = is_on(mod);
        if (top_ + i == selected_ && slot(highlighted()) < 0) {
            p.mark(row);
        }

        const retroeng::render::Rect box{row.x + 1, row.y + 1,
                                         toggle_width - 2, row.height - 2};
        DosDialog::bevel(p, box, !on);
        p.text_in(DosDialog::font,
                  is_system(mod) ? "SYS" : on ? "ON" : "OFF", box,
                  is_system(mod) ? DosDialog::greyed
                             : on ? MenuPainter::text_green
                                  : DosDialog::greyed);
        const retroeng::Vec4 colour =
            mod.health == retroeng::ModHealth::DoesNotOpen
                ? DosDialog::pending
                : is_system(mod) ? DosDialog::greyed
                             : on ? MenuPainter::text_green
                                  : MenuPainter::text_pale;
        const std::string kind_text = kind(mod);
        std::optional<retroeng::render::BitmapFont>& font =
            p.font(DosDialog::font);
        const int kind_width =
            font ? static_cast<int>(font->measure(kind_text)) : 0;
        p.text(DosDialog::font,
               fit(p, upper(mod.name),
                   row.width - toggle_width - kind_width - 10),
               static_cast<float>(row.x + toggle_width + 3),
               static_cast<float>(row.y + 2), colour, retroeng::render::TextAlign::left, hud::TextOrigin::utf8);
        p.text(DosDialog::font, kind_text,
               static_cast<float>(row.right()) - 2.0f,
               static_cast<float>(row.y + 2), DosDialog::greyed,
               retroeng::render::TextAlign::right);
    }

    if (static_cast<int>(rows_.size()) > visible_rows) {
        // Where the list stands: a thin bar down its right edge.
        const retroeng::render::Rect thumb =
            scroll_.thumb(at(track_rect), top_,
                          static_cast<int>(rows_.size()));
        p.fill(retroeng::render::Rect{thumb.right() - 3, thumb.y, 2,
                                      thumb.height},
               DosDialog::light);
    }

    const retroeng::ModEntry* selected = selected_mod();
    const bool movable = selected != nullptr && !is_system(*selected) &&
                         is_on(*selected);
    DosDialog::button(p, at(up_rect), "UP", movable);
    DosDialog::button(p, at(down_rect), "DOWN", movable);
    draw_info(p);
    if (menu().context().generate_hires) {
        // The dialogs' smaller font: the caption is long.
        const retroeng::render::Rect r = at(generate_rect);
        DosDialog::panel(p, r);
        p.text_in(DosDialog::font,
                  job_ ? std::string("GENERATING... ESC CANCELS")
                       : std::string(generate_caption),
                  r, job_ ? DosDialog::greyed : MenuPainter::text_pale);
    }

    if (std::optional<std::string> text = note()) {
        p.text_in(DosDialog::font, *text, at(note_rect), DosDialog::pending,
                  hud::TextOrigin::utf8);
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

// --- HiresNotice -----------------------------------------------------------

HiresNotice::HiresNotice()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

bool HiresNotice::due(const settings::MenuSettings& s, const MenuContext& c) {
    if (s.look != Look::Enhanced || s.hires_notice_seen ||
        !c.enhanced_available || !c.hires_textures) {
        return false;
    }
    const std::optional<bool> has = c.hires_textures();
    return has.has_value() && !*has;
}

void HiresNotice::opened() {
    if (!items().empty()) {
        return;
    }

    {
        MenuItem& item = add(MenuItem("mods", at(mods_rect)));
        item.activate = [this] {
            dismiss();
            menu().push(new ModsScreen());
        };
    }
    {
        MenuItem& item = add(MenuItem("ok", at(ok_rect)));
        item.activate = [this] { dismiss(); };
    }
    highlight = 1;
}

void HiresNotice::back() { dismiss(); }

void HiresNotice::dismiss() {
    menu().settings().hires_notice_seen = true;
    menu().changed();
    menu().pop();
}

void HiresNotice::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, std::string(title),
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    std::optional<retroeng::render::BitmapFont>& font = p.font(DosDialog::font);
    if (font) {
        const retroeng::render::Rect r = at(text_rect);
        float y = static_cast<float>(r.y);
        for (const std::string& line :
             ModsScreen::wrap(*font, text, r.width)) {
            if (y + static_cast<float>(font->line_height()) >
                static_cast<float>(r.bottom())) {
                break;
            }
            p.text(DosDialog::font, line,
                   static_cast<float>(r.x) +
                       static_cast<float>(r.width) * 0.5f,
                   y, MenuPainter::text_green,
                   retroeng::render::TextAlign::centre);
            y += static_cast<float>(font->line_height() + 2);
        }
    }

    DosDialog::button(p, at(mods_rect), "MODS");
    DosDialog::button(p, at(ok_rect), "OK");
    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

// --- GenerateBox -----------------------------------------------------------

GenerateBox::GenerateBox(std::function<void()> yes)
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale),
      yes_(std::move(yes)) {}

void GenerateBox::opened() {
    if (!items().empty()) {
        return;
    }

    {
        MenuItem& item = add(MenuItem("yes", at(yes_rect)));
        item.activate = [this] {
            menu().pop();
            if (yes_) {
                yes_();
            }
        };
    }
    {
        MenuItem& item = add(MenuItem("no", at(no_rect)));
        item.activate = [this] { menu().pop(); };
    }
    highlight = 1;
}

void GenerateBox::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font,
              std::string(ModsScreen::generate_caption),
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    std::optional<retroeng::render::BitmapFont>& font = p.font(DosDialog::font);
    if (font) {
        const retroeng::render::Rect r = at(text_rect);
        float y = static_cast<float>(r.y);
        for (const std::string& line :
             ModsScreen::wrap(*font, text, r.width)) {
            if (y + static_cast<float>(font->line_height()) >
                static_cast<float>(r.bottom())) {
                break;
            }
            p.text(DosDialog::font, line,
                   static_cast<float>(r.x) +
                       static_cast<float>(r.width) * 0.5f,
                   y, MenuPainter::text_green,
                   retroeng::render::TextAlign::centre);
            y += static_cast<float>(font->line_height() + 2);
        }
    }

    DosDialog::button(p, at(yes_rect), "YES");
    DosDialog::button(p, at(no_rect), "NO");
    if (const MenuItem* h = highlighted();
        h != nullptr && menu().current() == this) {
        p.highlight(*h);
    }
}

}  // namespace skynet::menu
