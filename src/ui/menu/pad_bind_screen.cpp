// Port of SkyNet.Game/Menu/PadBindScreen.cs.

#include "ui/menu/pad_bind_screen.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>

#include "ui/menu/dos_dialog.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/menu_system.h"

namespace skynet::menu {

using retroeng::platform::Bindings;
using retroeng::platform::PadRebind;

namespace {

// The actions first in the list, by name; the rest follow in the game's order.
constexpr std::array<std::string_view, 13> leading{
    "Fire",           "Throw",          "Jump",
    "Crouch",         "Use",            "Run",
    "Next weapon",    "Previous weapon", "Thrown item 1",
    "Thrown item 2",  "Thrown item 3",  "Thrown item 4",
    "Thrown item 5",
};

// The gamepad's fixed menu button (GamepadMap): not rebound.
constexpr std::string_view start_button = "Start";
// The keyboard's Delete by its binding name: clears a row as Left does.
constexpr std::string_view delete_key = "Delete";

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::string join(const std::vector<std::string>& parts) {
    std::string out;
    for (const std::string& part : parts) {
        if (!out.empty()) {
            out += ", ";
        }
        out += part;
    }
    return out;
}

}  // namespace

PadBindScreen::PadBindScreen()
    : PanelScreen(std::string(MenuLayout::options_image), panel_size,
                  MenuLayout::detail_scale) {}

Bindings* PadBindScreen::bindings() const { return menu().context().bindings; }

void PadBindScreen::opened() {
    if (!items().empty()) {
        return;
    }

    rows_ = make_rows(bindings());
    for (int i = 0; i < std::min(visible_rows, static_cast<int>(rows_.size()));
         ++i) {
        const int slot_index = i;
        MenuItem& item =
            add(MenuItem("row" + std::to_string(i), at(row_rect(i))));
        item.activate = [this, slot_index] { pick(top_ + slot_index); };
    }

    {
        MenuItem& item = add(MenuItem("default", at(default_rect)));
        item.activate = [this] { reset_defaults(); };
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
    highlight = 0;
}

std::vector<PadBindScreen::Row> PadBindScreen::make_rows(
    Bindings* bindings) {
    std::vector<Row> rows;
    rows.push_back(Row{RowKind::Move, "MOVE", -1});
    rows.push_back(Row{RowKind::Look, "LOOK", -1});
    if (bindings == nullptr) {
        return rows;
    }

    std::vector<int> order;
    for (std::string_view name : leading) {
        const int action = bindings->find(name);
        if (action >= 0) {
            order.push_back(action);
        }
    }
    for (int action = 0; action < bindings->count(); ++action) {
        if (std::find(order.begin(), order.end(), action) == order.end()) {
            order.push_back(action);
        }
    }

    const auto is_fixed = [bindings](int action) {
        const std::vector<std::string> pads = bindings->pad_bindings(action);
        return std::find(pads.begin(), pads.end(), std::string(start_button)) !=
               pads.end();
    };
    for (int action : order) {
        if (!is_fixed(action)) {
            rows.push_back(
                Row{RowKind::Action, upper(bindings->name(action)), action});
        }
    }
    for (int action : order) {
        if (is_fixed(action)) {
            rows.push_back(
                Row{RowKind::Fixed, upper(bindings->name(action)), action});
        }
    }
    return rows;
}

std::string PadBindScreen::value(int row) const {
    if (row == capturing_) {
        return std::string(waiting);
    }
    if (row < 0 || row >= static_cast<int>(rows_.size())) {
        return {};
    }

    const Row& r = rows_[static_cast<std::size_t>(row)];
    const bool right_moves =
        menu().settings().pad_sticks == settings::PadSticks::RightMoves;
    switch (r.kind) {
        case RowKind::Move:
            return right_moves ? "RIGHT STICK" : "LEFT STICK";
        case RowKind::Look:
            return right_moves ? "LEFT STICK" : "RIGHT STICK";
        default:
            break;
    }

    Bindings* b = bindings();
    if (b != nullptr && r.action >= 0) {
        const std::vector<std::string> pads = b->pad_bindings(r.action);
        if (!pads.empty()) {
            return upper(join(pads));
        }
    }
    return std::string(unbound);
}

void PadBindScreen::pick(int row) {
    select(row);
    if (row < 0 || row >= static_cast<int>(rows_.size())) {
        return;
    }

    switch (rows_[static_cast<std::size_t>(row)].kind) {
        case RowKind::Move:
        case RowKind::Look: {
            settings::MenuSettings& s = menu().settings();
            s.pad_sticks = s.pad_sticks == settings::PadSticks::LeftMoves
                               ? settings::PadSticks::RightMoves
                               : settings::PadSticks::LeftMoves;
            menu().changed();
            break;
        }
        case RowKind::Action:
            capturing_ = row;
            armed_ = false;
            break;
        default:
            menu().show_toast("START OPENS THE MENU");
            break;
    }
}

void PadBindScreen::clear(int row) {
    if (row < 0 || row >= static_cast<int>(rows_.size())) {
        return;
    }
    const Row& r = rows_[static_cast<std::size_t>(row)];
    Bindings* b = bindings();
    if (r.kind != RowKind::Action || b == nullptr) {
        return;
    }

    b->unbind_pad(r.action);
    save(*b);
}

void PadBindScreen::reset_defaults() {
    Bindings* b = bindings();
    if (b != nullptr) {
        b->reset_pad_bindings();
    }
    settings::MenuSettings& s = menu().settings();
    s.pad_bindings =
        b != nullptr ? PadRebind::snapshot(*b)
                     : std::map<std::string, std::vector<std::string>>{};
    s.pad_sticks = settings::PadSticks::LeftMoves;
    menu().changed();
}

void PadBindScreen::save(Bindings& b) {
    menu().settings().pad_bindings = PadRebind::snapshot(b);
    menu().changed();
}

int PadBindScreen::slot(const MenuItem* item) {
    if (item == nullptr) {
        return -1;
    }
    const std::string& id = item->id();
    if (id.rfind("row", 0) != 0) {
        return -1;
    }
    return std::atoi(id.c_str() + 3);
}

void PadBindScreen::select(int row) {
    const int count = static_cast<int>(rows_.size());
    selected_ = std::clamp(row, 0, std::max(0, count - 1));
    const int max_top = std::max(0, count - visible_rows);
    if (selected_ <= top_) {
        top_ = std::max(0, selected_ - 1);
    } else if (selected_ >= top_ + visible_rows - 1) {
        top_ = std::min(max_top, selected_ - visible_rows + 2);
    }

    top_ = std::clamp(top_, 0, max_top);
    for (int i = 0; i < static_cast<int>(items().size()); ++i) {
        if (items()[static_cast<std::size_t>(i)].id() ==
            "row" + std::to_string(selected_ - top_)) {
            highlight = i;
            return;
        }
    }
    highlight = -1;
}

bool PadBindScreen::intercept(const MenuInput& input) {
    if (capturing_ >= 0) {
        capture(input);
        return true;
    }

    const int row_slot = slot(highlighted());
    if (row_slot >= 0) {
        selected_ = std::min(top_ + row_slot,
                             static_cast<int>(rows_.size()) - 1);
    }

    const retroeng::render::Rect first = row_rect(0);
    const retroeng::render::Rect list{
        first.x, first.y, first.width, visible_rows * row_pitch};
    if (scroll_.update(input, pointer_at(), top_,
                       static_cast<int>(rows_.size()), list,
                       retroeng::render::Rect{0, 0, 0, 0})) {
        selected_ = std::clamp(
            selected_, top_,
            std::min(static_cast<int>(rows_.size()), top_ + visible_rows) - 1);
        if (row_slot >= 0) {
            for (int i = 0; i < static_cast<int>(items().size()); ++i) {
                if (items()[static_cast<std::size_t>(i)].id() ==
                    "row" + std::to_string(selected_ - top_)) {
                    highlight = i;
                    break;
                }
            }
        }
        return true;
    }

    if (input.pointer || row_slot < 0) {
        return false;
    }

    if (input.left || input.erase ||
        std::string_view(input.control) == delete_key) {
        clear(selected_);
        return true;
    }

    if (!(input.up || input.down)) {
        return false;
    }

    const int next = selected_ + (input.down ? 1 : -1);
    if (next < 0 || next >= static_cast<int>(rows_.size())) {
        return false;
    }

    select(next);
    return true;
}

void PadBindScreen::capture(const MenuInput& input) {
    if (!armed_) {
        armed_ = true;
        return;
    }

    const std::string& pad = input.pad_control;
    const std::string_view pad_name(pad);
    Bindings* b = bindings();
    if (!pad.empty() && pad_name != start_button && b != nullptr) {
        if (capturing_ >= 0 &&
            capturing_ < static_cast<int>(rows_.size()) &&
            PadRebind::apply(
                *b, rows_[static_cast<std::size_t>(capturing_)].action, pad)) {
            save(*b);
        }
        capturing_ = -1;
        return;
    }

    if (input.back || pad_name == start_button) {
        capturing_ = -1;
    }
}

void PadBindScreen::back() {
    capturing_ = -1;
    menu().pop();
}

void PadBindScreen::draw_scroll_marks(MenuPainter& p) {
    const retroeng::Vec4 mark{0.35f, 0.85f, 0.45f, 0.85f};
    if (top_ > 0) {
        p.fill(at(retroeng::render::Rect{panel_size.width - 5, row_top - 1, 2,
                                         4}),
               mark);
    }
    if (top_ + visible_rows < static_cast<int>(rows_.size())) {
        p.fill(at(retroeng::render::Rect{
                   panel_size.width - 5, row_top + visible_rows * row_pitch - 5,
                   2, 4}),
               mark);
    }
}

void PadBindScreen::draw(MenuPainter& p) {
    DosDialog::panel(p, retroeng::render::Rect{origin.x, origin.y, size().width,
                                               size().height});
    p.text_in(DosDialog::title_font, "GAMEPAD BUTTONS",
              at(retroeng::render::Rect{0, 4, size().width, 14}),
              MenuPainter::text_pale);
    for (int i = 0; i < visible_rows && top_ + i < static_cast<int>(rows_.size());
         ++i) {
        const int row = top_ + i;
        const retroeng::render::Rect box =
            at(retroeng::render::Rect{value_box.x, row_top + i * row_pitch,
                                      value_box.width, value_box.height});
        const bool fixed_row =
            rows_[static_cast<std::size_t>(row)].kind == RowKind::Fixed;
        p.text(DosDialog::font, rows_[static_cast<std::size_t>(row)].label,
               static_cast<float>(origin.x) + 10.0f,
               static_cast<float>(box.y) + 2.0f,
               fixed_row ? DosDialog::light : MenuPainter::text_pale);
        DosDialog::box(p, box);
        const retroeng::Vec4 colour =
            row == capturing_
                ? DosDialog::pending
                : fixed_row ? DosDialog::light : MenuPainter::text_green;
        p.text_in(DosDialog::font, value(row), box, colour);
    }

    draw_scroll_marks(p);
    p.text_in(DosDialog::font,
              std::string(capturing_ >= 0 ? wait_hint : hint),
              at(hint_rect),
              capturing_ >= 0 ? DosDialog::pending : MenuPainter::text_pale);
    DosDialog::button(p, at(default_rect), "DEFAULT");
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
