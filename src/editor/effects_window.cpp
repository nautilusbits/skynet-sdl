#include "editor/effects_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/effect_stage.h"
#include "editor/help_tips.h"
#include "editor/table_sources.h"

namespace skynet::editor {
namespace {

constexpr float list_width = 150.0f;
constexpr float preview_share = 0.45f;
constexpr float reset_width = 52.0f;
constexpr float field_width = 90.0f;
constexpr float float_drag_share = 0.005f;
constexpr float min_float_drag = 0.001f;

const ImVec4& changed_colour() {
    static const ImVec4 colour{1.0f, 0.7f, 0.25f, 1.0f};
    return colour;
}

const ImVec4& panel_colour() {
    static const ImVec4 colour{0.1f, 0.1f, 0.11f, 0.97f};
    return colour;
}

/// Title + WindowId: the title, the id that keeps the window's place.
const char* window_title() {
    static const std::string text =
        std::string(EffectsWindow::title) + EffectsWindow::window_id;
    return text.c_str();
}

std::string join(const std::vector<std::string>& words,
                 std::string_view separator) {
    std::string text;
    for (const std::string& word : words) {
        if (!text.empty()) {
            text += separator;
        }
        text += word;
    }
    return text;
}

}  // namespace

EffectsWindow::EffectsWindow(
    std::function<TableGrid*()> grid,
    std::function<retroeng::editor::UndoStack&()> history)
    : grid_(std::move(grid)), history_(std::move(history)) {}

std::optional<std::string> EffectsWindow::selected() const {
    TableGrid* table = grid_ ? grid_() : nullptr;
    if (table == nullptr) {
        return std::nullopt;
    }
    const Row* row = selected_row(*table);
    return row != nullptr
               ? std::optional<std::string>(TableGrid::key_of(*row))
               : std::nullopt;
}

bool EffectsWindow::select(const std::string& key) {
    TableGrid* table = grid_ ? grid_() : nullptr;
    if (table == nullptr || table->row(key) == nullptr) {
        return false;
    }

    selected_ = key;
    if (shown) {
        shown();
    }
    return true;
}

std::string EffectsWindow::set(const std::string& field,
                               const CellValue& value) {
    TableGrid* table = grid_ ? grid_() : nullptr;
    const Row* row = table != nullptr ? selected_row(*table) : nullptr;
    if (table == nullptr || row == nullptr) {
        return "Effects: no effect";
    }

    return table->set(history_(), TableGrid::key_of(*row),
                      column_of(*table, field), value);
}

std::string EffectsWindow::reset(const std::string& field) {
    TableGrid* table = grid_ ? grid_() : nullptr;
    const Row* row = table != nullptr ? selected_row(*table) : nullptr;
    if (table == nullptr || row == nullptr) {
        return "Effects: no effect";
    }

    return table->revert_cell(history_(), TableGrid::key_of(*row),
                              column_of(*table, field));
}

std::string EffectsWindow::reset_row() {
    TableGrid* table = grid_ ? grid_() : nullptr;
    const Row* row = table != nullptr ? selected_row(*table) : nullptr;
    if (table == nullptr || row == nullptr) {
        return "Effects: no effect";
    }

    return table->revert_row(history_(), TableGrid::key_of(*row));
}

std::string EffectsWindow::save() {
    TableGrid* table = grid_ ? grid_() : nullptr;
    if (table == nullptr) {
        return "Effects: the table does not read";
    }
    if (!table->folder()) {
        return "No mod to save to (File > Save As picks one)";
    }

    try {
        const std::vector<std::string> written = table->save();
        if (saved) {
            saved();
        }
        return "Effects saved to " + *table->folder() + ": " +
               (written.empty() ? "nothing to write" : join(written, ", "));
    } catch (const std::exception& error) {
        return "Effects: not saved (" + std::string(error.what()) + ")";
    }
}

void EffectsWindow::step(float seconds) {
    if (stage == nullptr) {
        return;
    }

    TableGrid* table = grid_ ? grid_() : nullptr;
    if (table == nullptr) {
        return;
    }
    const Row* row = selected_row(*table);
    if (row == nullptr) {
        return;
    }

    stage->show(TableGrid::key_of(*row), table->columns(), *row);
    stage->advance(playing_ ? seconds : 0.0f);
}

void EffectsWindow::register_commands(
    retroeng::commands::CommandRegistry& registry) {
    retroeng::commands::Command open;
    open.name = "effect.open";
    open.usage = "effect.open <effect>";
    open.run = [this](const retroeng::commands::CommandArgs& args) {
        const std::string& key = args.word(0);
        return select(key) ? "Effects: " + key
                           : "No effect " + key + ": " + join(keys(), ", ");
    };
    open.help = "shows an effect in the Effects window";
    open.arguments = [this](int index) {
        return index == 0 ? keys() : std::vector<std::string>{};
    };
    registry.add(std::move(open));

    registry.add(
        "effect.trigger", "effect.trigger",
        [this](const retroeng::commands::CommandArgs&) { return trigger(); },
        "fires the shown effect once more (an explosion)");
    registry.add(
        "effect.save", "effect.save",
        [this](const retroeng::commands::CommandArgs&) { return save(); },
        "writes the changed effects into the save mod");
}

std::string EffectsWindow::trigger() {
    if (stage == nullptr) {
        return "Effects: no preview";
    }
    const std::optional<std::string> key = selected();
    if (!key) {
        return "Effects: no preview";
    }

    stage->trigger();
    return "Effects: " + *key + " triggered";
}

// ---- the window ------------------------------------------------------------

void EffectsWindow::draw(bool& open) {
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (!ImGui::Begin(window_title(), &open, flags)) {
        ImGui::End();
        return;
    }
    help_tips::window(HelpPanel::Effects);

    PlayKey::poll(*this);
    const double now = ImGui::GetTime();
    step(last_time_ < 0.0 ? 0.0f : static_cast<float>(now - last_time_));
    last_time_ = now;

    TableGrid* table = grid_ ? grid_() : nullptr;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, panel_colour());
    preview();
    list(table);
    ImGui::SameLine();
    fields(table);
    ImGui::PopStyleColor();
    ImGui::End();
}

// The 3D area: the stage's picture (EffectStage::render draws it).
void EffectsWindow::preview() {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 size{
        std::max(avail.x, 32.0f),
        std::max(std::round(avail.y * preview_share), 32.0f)};
    if (stage != nullptr) {
        stage->picture(retroeng::Vec2{size.x, size.y});
    } else {
        ImGui::InvisibleButton("##effectView", size);
    }

    ImGui::GetWindowDrawList()->AddText(
        ImVec2{at.x + 6.0f, at.y + 4.0f},
        ImGui::GetColorU32(ImGuiCol_TextDisabled),
        stage != nullptr ? stage->hint().c_str() : "no preview");
}

// The effects, changed ones amber with a '*'.
void EffectsWindow::list(TableGrid* table) {
    if (!ImGui::BeginChild("##effects", ImVec2{list_width, 0.0f},
                           ImGuiChildFlags_Borders)) {
        ImGui::EndChild();
        return;
    }

    if (table == nullptr) {
        ImGui::TextWrapped("The effects table does not read: see the log.");
    }

    const Row* selected = table != nullptr ? selected_row(*table) : nullptr;
    if (table != nullptr) {
        for (const Row& row : table->rows()) {
            const std::string key = TableGrid::key_of(row);
            const bool changed = table->row_changed(row);
            if (changed) {
                ImGui::PushStyleColor(ImGuiCol_Text, changed_colour());
            }

            const std::string label = changed ? key + " *" : key;
            if (ImGui::Selectable(label.c_str(), &row == selected)) {
                selected_ = key;
            }

            if (changed) {
                ImGui::PopStyleColor();
            }
        }
    }

    ImGui::EndChild();
}

// The toolbar and the selected effect's fields: name, value, Reset (amber:
// differs from the base).
void EffectsWindow::fields(TableGrid* table) {
    if (!ImGui::BeginChild("##fields", ImVec2{0.0f, 0.0f},
                           ImGuiChildFlags_Borders)) {
        ImGui::EndChild();
        return;
    }

    const Row* row = table != nullptr ? selected_row(*table) : nullptr;
    toolbar(table, row);
    // Reset to default rebuilds the row in the grid (put_row), so the row is
    // taken again after the toolbar.
    row = table != nullptr ? selected_row(*table) : nullptr;
    if (table == nullptr || row == nullptr) {
        ImGui::EndChild();
        return;
    }

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_ScrollY;
    if (ImGui::BeginTable("##props", 3, flags,
                          ImGui::GetContentRegionAvail())) {
        ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthFixed,
                                field_width);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("reset", ImGuiTableColumnFlags_WidthFixed,
                                reset_width);
        const std::string key = TableGrid::key_of(*row);
        std::optional<std::vector<std::string>> read_fields;
        if (reads) {
            read_fields = reads(key);
        }
        const std::vector<GridColumn>& columns = table->columns();
        for (int c = 1; c < static_cast<int>(columns.size()); ++c) {
            ImGui::PushID(c);
            bool read = true;
            if (read_fields) {
                read = std::find(read_fields->begin(), read_fields->end(),
                                 columns[static_cast<std::size_t>(c)].key) !=
                       read_fields->end();
            }
            field(*table, *row, key, c,
                  read ? FieldUse::Read : FieldUse::Unread);
            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    ImGui::EndChild();
}

void EffectsWindow::toolbar(TableGrid* table, const Row* row) {
    ImGui::BeginDisabled(stage == nullptr);
    if (ImGui::Button(playing_ ? "Pause###play" : "Play###play")) {
        playing_ = !playing_;
    }

    PlayKey::tooltip();

    ImGui::SameLine();
    if (ImGui::Button(help_texts::label(HelpPanel::Effects, "Trigger"))) {
        retroeng::Log::info("Edit", trigger());
    }
    help_tips::item(HelpPanel::Effects, "Trigger");

    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(table == nullptr || !table->folder() ||
                         !table->dirty());
    if (ImGui::Button("Save")) {
        retroeng::Log::info("Edit", save());
    }

    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(table == nullptr || row == nullptr ||
                         !table->row_changed(*row));
    if (ImGui::Button("Reset to default")) {
        retroeng::Log::info("Edit", reset_row());
    }

    ImGui::EndDisabled();
    if (table == nullptr) {
        return;
    }

    const std::string folder =
        table->folder()
            ? std::filesystem::path(*table->folder()).filename().string()
            : "no mod (File > Save As)";
    const std::string state = std::to_string(table->changed_rows()) +
                              " changed" +
                              (table->dirty() ? ", unsaved" : "") + " -> " +
                              folder;
    ImGui::TextColored(
        table->dirty() ? changed_colour()
                       : ImGui::GetStyle().Colors[ImGuiCol_Text],
        "%s", state.c_str());
}

void EffectsWindow::field(TableGrid& table, const Row& row,
                          const std::string& key, int column, FieldUse use) {
    const GridColumn& info =
        table.columns().at(static_cast<std::size_t>(column));
    const bool changed = table.cell_changed(row, column);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    if (use == FieldUse::Unread) {
        ImGui::TextDisabled("%s", info.key.c_str());
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s does not read %s", key.c_str(),
                              info.key.c_str());
        }
    } else if (changed) {
        ImGui::TextColored(changed_colour(), "%s", info.key.c_str());
    } else {
        ImGui::TextUnformatted(info.key.c_str());
    }

    if (changed && ImGui::IsItemHovered()) {
        const Row* base = table.base_of(row);
        if (base != nullptr) {
            ImGui::SetTooltip(
                "default: %s",
                info.label(base->at(static_cast<std::size_t>(column)))
                    .c_str());
        } else {
            ImGui::SetTooltip("a row the base does not have");
        }
    }

    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::BeginDisabled(info.read_only || use == FieldUse::Unread);
    edit(table, info, key, column,
         row.at(static_cast<std::size_t>(column)));
    ImGui::EndDisabled();

    ImGui::TableSetColumnIndex(2);
    ImGui::BeginDisabled(!changed || table.base_of(row) == nullptr);
    if (ImGui::SmallButton("Reset")) {
        retroeng::Log::info("Edit", table.revert_cell(history_(), key, column));
    }

    ImGui::EndDisabled();
}

// A field's editor: a drag for numbers (each drag one merged undo step), a
// combo of choices, else text.
void EffectsWindow::edit(TableGrid& table, const GridColumn& column,
                         const std::string& key, int index,
                         const CellValue& value) {
    if (column.kind == CellKind::Float) {
        double number = 0.0;
        bool numeric = true;
        if (const double* decimal = std::get_if<double>(&value)) {
            number = *decimal;
        } else if (const long long* whole = std::get_if<long long>(&value)) {
            number = static_cast<double>(*whole);
        } else {
            numeric = false;
        }

        if (numeric) {
            float shown_value = static_cast<float>(number);
            const float speed = std::max(std::fabs(shown_value) * float_drag_share,
                                         min_float_drag);
            if (ImGui::DragFloat("##v", &shown_value, speed, 0.0f, 0.0f,
                                 "%.4g")) {
                table.set(history_(), key, index,
                          CellValue{static_cast<double>(shown_value)});
            }
            return;
        }
    } else if (column.kind == CellKind::Int) {
        const long long* whole = std::get_if<long long>(&value);
        if (whole != nullptr && *whole >= std::numeric_limits<int>::min() &&
            *whole <= std::numeric_limits<int>::max()) {
            int shown_value = static_cast<int>(*whole);
            if (ImGui::DragInt("##v", &shown_value, 0.2f)) {
                table.set(history_(), key, index,
                          CellValue{static_cast<long long>(shown_value)});
            }
            return;
        }
    } else if (column.kind == CellKind::Choice) {
        if (!ImGui::BeginCombo("##v", column.label(value).c_str(),
                               ImGuiComboFlags_HeightLarge)) {
            return;
        }
        for (const GridChoice& choice : column.choices) {
            const bool chosen = TableGrid::same(choice.value, value);
            if (ImGui::Selectable(choice.label.c_str(), chosen) && !chosen) {
                table.set(history_(), key, index, choice.value);
            }
        }
        ImGui::EndCombo();
        return;
    }

    const std::string text = TableGrid::text(value);
    char buffer[257];
    std::snprintf(buffer, sizeof buffer, "%s", text.c_str());
    const ImGuiInputTextFlags input =
        column.kind == CellKind::Text ? ImGuiInputTextFlags_None
                                      : ImGuiInputTextFlags_CharsScientific;
    CellValue parsed;
    if (ImGui::InputText("##v", buffer, sizeof buffer, input) &&
        TableGrid::try_parse(column, buffer, parsed) &&
        !TableGrid::same(parsed, value)) {
        table.set(history_(), key, index, parsed);
    }
}

const Row* EffectsWindow::selected_row(TableGrid& grid) const {
    const Row* row = selected_ ? grid.row(*selected_) : nullptr;
    if (row != nullptr) {
        return row;
    }
    return grid.rows().empty() ? nullptr : &grid.rows().front();
}

std::vector<std::string> EffectsWindow::keys() const {
    std::vector<std::string> names;
    TableGrid* table = grid_ ? grid_() : nullptr;
    if (table == nullptr) {
        return names;
    }

    names.reserve(table->rows().size());
    for (const Row& row : table->rows()) {
        names.push_back(TableGrid::key_of(row));
    }
    return names;
}

int EffectsWindow::column_of(TableGrid& table, const std::string& field) {
    const std::vector<GridColumn>& columns = table.columns();
    for (std::size_t c = 0; c < columns.size(); ++c) {
        if (retroeng::commands::equals_ignore_case(columns[c].key, field)) {
            return static_cast<int>(c);
        }
    }

    throw retroeng::commands::CommandUsageException(
        table.source().name() + " has no field " + field);
}

}  // namespace skynet::editor
