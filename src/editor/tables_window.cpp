#include "editor/tables_window.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "assets/mods/mod_content.h"
#include "editor/help_tips.h"
#include "editor/robot_table_source.h"
#include "editor/table_order.h"

namespace skynet::editor {
namespace {

/// Column `key` of table `table`: "weapons.rate"; the robots' as the robot
/// type section names them.
const ItemHelp* column_help(const std::string& table, const std::string& key) {
    if (table == RobotTableSource::table_name) {
        return help_texts::find(HelpPanel::RobotType, key);
    }
    return help_texts::find(HelpPanel::Tables, table + "." + key);
}

/// C# Path.GetFileName (`target` a folder path).
std::string save_name(const std::optional<std::string>& target) {
    return target ? std::filesystem::path(*target).filename().string()
                  : std::string();
}

bool same_name(std::string_view left, std::string_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
}

const char* kind_name(CellKind kind) {
    switch (kind) {
        case CellKind::Int:
            return "Int";
        case CellKind::Float:
            return "Float";
        case CellKind::Text:
            return "Text";
        case CellKind::Choice:
            return "Choice";
    }
    return "Int";
}

std::string join(const std::vector<std::string>& lines,
                 std::string_view separator) {
    std::string text;
    for (const std::string& line : lines) {
        if (!text.empty()) {
            text += separator;
        }
        text += line;
    }
    return text;
}

}  // namespace

TablesWindow::TablesWindow(
    std::vector<std::unique_ptr<TableSource>> sources,
    std::function<retroeng::editor::UndoStack&()> history,
    std::function<std::optional<std::string>()> folder)
    : sources_(std::move(sources)),
      history_(std::move(history)),
      folder_(std::move(folder)),
      table_(sources_.empty() ? std::string() : sources_.front()->name()) {}

bool TablesWindow::dirty() const {
    for (const Entry& entry : entries_) {
        if (entry.grid->dirty()) {
            return true;
        }
    }
    return false;
}

TablesWindow::Entry* TablesWindow::find_entry(const std::string& name) {
    for (Entry& entry : entries_) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

const TableSource* TablesWindow::source_of(const std::string& name) const {
    for (const std::unique_ptr<TableSource>& source : sources_) {
        if (source->name() == name) {
            return source.get();
        }
    }
    return nullptr;
}

retroeng::editor::UndoStack& TablesWindow::history() { return history_(); }

std::optional<std::string> TablesWindow::target_folder() const {
    return folder_ ? folder_() : std::optional<std::string>();
}

retroeng::VirtualFileSystem* TablesWindow::under(
    const std::shared_ptr<retroeng::VirtualFileSystem>& files,
    const std::optional<std::string>& target) {
    if (!files) {
        return nullptr;
    }

    // Made anew from the mods mounted now, as the C# Under() did (a remount
    // with the same names may bring different mounts). Shares their mounts and
    // is never destroyed: disposing it would dispose mounts ModContent still
    // uses (a ZIP's handle).
    retroeng::VirtualFileSystem* vfs = new retroeng::VirtualFileSystem();
    const std::string name = save_name(target);
    for (const std::shared_ptr<retroeng::VfsMountInfo>& mount :
         files->mounts()) {
        if (!same_name(mount->name, name)) {
            vfs->mount(mount->mount, mount->priority, mount->name);
        }
    }
    return vfs;
}

TableGrid* TablesWindow::grid(const std::string& name) {
    const std::optional<std::string> target = target_folder();
    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        mods::ModContent::files();
    const void* identity = files.get();
    if (identity != files_) {
        files_ = identity;

        // A remount that keeps the mods under the save mod (a save mounting
        // it on top) keeps the grids and the undo steps that point at them;
        // another set of mods reads them again.
        const std::string key = [&files, &target] {
            const std::string name = save_name(target);
            std::string text;
            if (files) {
                for (const std::shared_ptr<retroeng::VfsMountInfo>& mount :
                     files->mounts()) {
                    if (same_name(mount->name, name)) {
                        continue;
                    }
                    if (!text.empty()) {
                        text += "|";
                    }
                    text += mount->name + "@" +
                            std::to_string(mount->priority);
                }
            }
            return text;
        }();
        if (key != under_key_) {
            entries_.erase(
                std::remove_if(entries_.begin(), entries_.end(),
                               [](const Entry& entry) {
                                   return !entry.grid->dirty();
                               }),
                entries_.end());
        }
        under_key_ = key;
    }

    Entry* existing = find_entry(name);
    if (existing != nullptr &&
        (existing->grid->folder() == target || existing->grid->dirty())) {
        return existing->grid.get();
    }

    const TableSource* source = source_of(name);
    if (source == nullptr) {
        return nullptr;
    }

    try {
        std::unique_ptr<TableGrid> built = std::make_unique<TableGrid>(
            *source, under(files, target), target);
        TableGrid* raw = built.get();
        built->changed = [this, raw] {
            if (edited) {
                edited(*raw);
            }
        };
        if (existing != nullptr) {
            existing->grid = std::move(built);
        } else {
            entries_.push_back(Entry{name, std::move(built)});
        }
        return raw;
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit", "Table " + name + ": " + e.what());
        return nullptr;
    }
}

bool TablesWindow::show(const std::string& name) {
    if (source_of(name) == nullptr) {
        return false;
    }
    table_ = name;
    if (shown) {
        shown();
    }
    return true;
}

bool TablesWindow::show(const std::string& name, const std::string& key) {
    if (!show(name)) {
        return false;
    }
    selected_key_ = key;
    selected_column_ = 0;
    scroll_to_ = key;
    filter_.clear();
    filter_text_[0] = '\0';
    changed_only_ = false;
    return true;
}

std::string TablesWindow::save() {
    const std::optional<std::string> target = target_folder();
    if (!target) {
        return "No mod to save to (File > Save As picks one)";
    }

    std::vector<std::string> lines;
    for (Entry& entry : entries_) {
        if (!entry.grid->dirty()) {
            continue;
        }
        if (entry.grid->folder() != target) {
            lines.push_back(entry.name + ": read for another mod, not saved");
            continue;
        }
        try {
            const std::vector<std::string> written = entry.grid->save();
            lines.push_back(
                entry.name + ": " +
                (written.empty() ? std::string("nothing to write")
                                 : join(written, ", ")));
        } catch (const std::exception& e) {
            lines.push_back(entry.name + ": not saved (" + e.what() + ")");
        }
    }

    if (lines.empty()) {
        return "Tables: nothing changed";
    }

    if (saved) {
        saved();
    }
    return "Tables saved to " + *target + ": " + join(lines, "; ");
}

// ---- commands ----

std::string TablesWindow::with_grid(
    const retroeng::commands::CommandArgs& args,
    const std::function<std::string(TableGrid&, const Row&)>& run) {
    TableGrid* found = grid(args.word(0));
    if (found == nullptr) {
        return "No table " + args.word(0);
    }
    const Row* row = found->row(args.word(1));
    if (row == nullptr) {
        return args[0] + ": no row " + args[1];
    }
    return run(*found, *row);
}

int TablesWindow::column_of(TableGrid& current, const std::string& key) {
    const std::vector<GridColumn>& columns = current.columns();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].key.size() == key.size() &&
            std::equal(columns[i].key.begin(), columns[i].key.end(),
                       key.begin(),
                       [](char a, char b) {
                           return std::tolower(static_cast<unsigned char>(a)) ==
                                  std::tolower(static_cast<unsigned char>(b));
                       })) {
            return static_cast<int>(i);
        }
    }
    throw retroeng::commands::CommandUsageException(
        current.source().name() + " has no column " + key);
}

std::string TablesWindow::cell(TableGrid& current, const Row& row,
                               const std::string& column) {
    return TableGrid::text(row.at(
        static_cast<std::size_t>(column_of(current, column))));
}

void TablesWindow::register_commands(
    retroeng::commands::CommandRegistry& registry) {
    std::vector<std::string> names;
    names.reserve(sources_.size());
    for (const std::unique_ptr<TableSource>& source : sources_) {
        names.push_back(source->name());
    }

    registry.add(
        "table.list", "table.list",
        [this](const retroeng::commands::CommandArgs&) {
            std::string out;
            for (const std::unique_ptr<TableSource>& source : sources_) {
                if (!out.empty()) {
                    out += "\n";
                }
                if (TableGrid* found = grid(source->name())) {
                    out += source->name() + ": " +
                           std::to_string(found->rows().size()) +
                           " rows, " +
                           std::to_string(found->changed_rows()) + " changed" +
                           (found->dirty() ? ", unsaved" : "");
                } else {
                    out += source->name() + ": does not read";
                }
            }
            return out;
        },
        "the tables the Tables window edits");

    retroeng::commands::Command open;
    open.name = "table.open";
    open.usage = "table.open <table>";
    open.run = [this, names](const retroeng::commands::CommandArgs& args) {
        return show(args.word(0))
                   ? "Tables: " + args.word(0)
                   : "No table " + args.word(0) + ": " + join(names, ", ");
    };
    open.help = "shows a table in the Tables window";
    open.arguments = [names](int index) {
        return index == 0 ? names : std::vector<std::string>{};
    };
    registry.add(std::move(open));

    retroeng::commands::Command get;
    get.name = "table.get";
    get.usage = "table.get <table> <key> [column]";
    get.run = [this](const retroeng::commands::CommandArgs& args) {
        return with_grid(
            args, [&args](TableGrid& found, const Row& row) {
                if (const std::optional<std::string> column =
                        args.optional_word(2)) {
                    return args[1] + " " + *column + " = " +
                           cell(found, row, *column);
                }
                std::string out;
                const std::vector<GridColumn>& columns = found.columns();
                for (std::size_t i = 0;
                     i < columns.size() && i < row.size(); ++i) {
                    if (!out.empty()) {
                        out += ", ";
                    }
                    out += columns[i].key + " " + TableGrid::text(row[i]);
                }
                return out;
            });
    };
    get.help = "a row's cells, or one";
    get.arguments = [names](int index) {
        return index == 0 ? names : std::vector<std::string>{};
    };
    registry.add(std::move(get));

    retroeng::commands::Command set;
    set.name = "table.set";
    set.usage = "table.set <table> <key> <column> <value>";
    set.run = [this](const retroeng::commands::CommandArgs& args) {
        return with_grid(
            args, [this, &args](TableGrid& found, const Row&) {
                const int column = column_of(found, args.word(2));
                CellValue value;
                if (!TableGrid::try_parse(found.columns().at(
                                              static_cast<std::size_t>(
                                                  column)),
                                          args.rest(3), value)) {
                    return args.rest(3) + " is not a " +
                           kind_name(found.columns()
                                         .at(static_cast<std::size_t>(column))
                                         .kind) +
                           " value";
                }
                return found.set(history(), args[1], column, value);
            });
    };
    set.help = "sets a cell (an undo step; table.save writes it)";
    set.arguments = [names](int index) {
        return index == 0 ? names : std::vector<std::string>{};
    };
    registry.add(std::move(set));

    retroeng::commands::Command revert;
    revert.name = "table.revert";
    revert.usage = "table.revert <table> <key> [column]";
    revert.run = [this](const retroeng::commands::CommandArgs& args) {
        return with_grid(
            args, [this, &args](TableGrid& found, const Row&) {
                if (const std::optional<std::string> column =
                        args.optional_word(2)) {
                    return found.revert_cell(history(), args[1],
                                             column_of(found, *column));
                }
                return found.revert_row(history(), args[1]);
            });
    };
    revert.help = "puts a row or a cell back to the base";
    revert.arguments = [names](int index) {
        return index == 0 ? names : std::vector<std::string>{};
    };
    registry.add(std::move(revert));

    retroeng::commands::Command add;
    add.name = "table.add";
    add.usage = "table.add <table> <from key>";
    add.run = [this](const retroeng::commands::CommandArgs& args) {
        return with_grid(args, [this, &args](TableGrid& found, const Row&) {
            const std::optional<std::string> key =
                found.add_row(history(), args[1]);
            return key ? found.source().name() + ": row " + *key + " added"
                       : found.source().name() + " takes no new rows";
        });
    };
    add.help =
        "adds a row copied from another (a robot type: a new type over the "
        "same base)";
    add.arguments = [names](int index) {
        return index == 0 ? names : std::vector<std::string>{};
    };
    registry.add(std::move(add));

    registry.add(
        "table.save", "table.save",
        [this](const retroeng::commands::CommandArgs&) { return save(); },
        "writes the changed rows of every table into the save mod");
}

// ---- the window ----

void TablesWindow::draw(bool& open) {
    if (!ImGui::Begin(title, &open)) {
        ImGui::End();
        return;
    }
    help_tips::window(HelpPanel::Tables);

    TableGrid* current = grid(table_);
    toolbar(current);
    if (current != nullptr) {
        sheet(*current);
    }

    ImGui::End();
}

void TablesWindow::toolbar(TableGrid* current) {
    ImGui::SetNextItemWidth(160.0f);
    const bool listed = ImGui::BeginCombo("##table", table_.c_str());
    help_tips::item(HelpPanel::Tables, "table");
    if (listed) {
        for (const std::unique_ptr<TableSource>& source : sources_) {
            const Entry* entry = nullptr;
            for (const Entry& candidate : entries_) {
                if (candidate.name == source->name()) {
                    entry = &candidate;
                    break;
                }
            }
            const bool is_dirty = entry != nullptr && entry->grid->dirty();
            const std::string label =
                source->name() + (is_dirty ? " *" : "");
            if (ImGui::Selectable(label.c_str(),
                                  source->name() == table_)) {
                table_ = source->name();
                selected_key_.reset();
                selected_column_ = -1;
                sort_column_ = 0;
                sort_ascending_ = true;
            }
        }
        ImGui::EndCombo();
    }

    const std::optional<std::string> target = target_folder();
    ImGui::SameLine();
    ImGui::BeginDisabled(!target.has_value() || !dirty());
    if (ImGui::Button("Save")) {
        retroeng::Log::info("Edit", save());
    }
    ImGui::EndDisabled();

    const Row* row = (current != nullptr && selected_key_)
                         ? current->row(*selected_key_)
                         : nullptr;

    ImGui::SameLine();
    ImGui::BeginDisabled(row == nullptr || !current->row_changed(*row));
    if (ImGui::Button("Revert row")) {
        retroeng::Log::info("Edit", current->revert_row(history(), *selected_key_));
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(row == nullptr || selected_column_ <= 0 ||
                         current->base_of(*row) == nullptr ||
                         !current->cell_changed(*row, selected_column_));
    if (ImGui::Button("Revert cell")) {
        retroeng::Log::info(
            "Edit", current->revert_cell(history(), *selected_key_,
                                      selected_column_));
    }
    ImGui::EndDisabled();

    if (current != nullptr && current->source().can_add()) {
        ImGui::SameLine();
        ImGui::BeginDisabled(row == nullptr);
        if (ImGui::Button("Add row")) {
            if (const std::optional<std::string> key =
                    current->add_row(history(), *selected_key_)) {
                selected_key_ = *key;
            }
        }
        ImGui::EndDisabled();
        help_tips::item(HelpPanel::Tables, "Add row");
    }

    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::InputTextWithHint("##tableFilter", "filter", filter_text_,
                                 sizeof filter_text_)) {
        filter_.assign(filter_text_);
    }
    ImGui::SameLine();
    ImGui::Checkbox("changed only", &changed_only_);

    if (current == nullptr) {
        const ImVec4 unsaved(1.0f, 0.8f, 0.3f, 1.0f);
        ImGui::TextColored(unsaved, "%s",
                           "The table does not read: see the log.");
        return;
    }

    std::string state =
        std::to_string(current->changed_rows()) + " rows differ from the base" +
        (current->dirty() ? ", unsaved" : "") + " -> " +
        (target ? save_name(target) : std::string("no mod chosen (File > Choose Mod to Save To...)"));
    if (current->dirty()) {
        const ImVec4 unsaved(1.0f, 0.8f, 0.3f, 1.0f);
        ImGui::TextColored(unsaved, "%s", state.c_str());
    } else {
        ImGui::TextUnformatted(state.c_str());
    }
}

void TablesWindow::sheet(TableGrid& current) {
    const std::vector<GridColumn>& columns = current.columns();
    const ImGuiTableFlags flags =
        ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable |
        ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
        ImGuiTableFlags_BordersOuter | ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable("##grid", static_cast<int>(columns.size()), flags,
                           ImGui::GetContentRegionAvail())) {
        return;
    }

    ImGui::TableSetupScrollFreeze(1, 1);
    for (std::size_t c = 0; c < columns.size(); ++c) {
        const float width = columns[c].kind == CellKind::Choice || c == 0
                                ? 130.0f
                                : columns[c].kind == CellKind::Text ? 110.0f
                                                                    : 64.0f;
        ImGui::TableSetupColumn(
            columns[c].key.c_str(),
            c == 0 ? ImGuiTableColumnFlags_DefaultSort |
                         ImGuiTableColumnFlags_NoHide
                   : ImGuiTableColumnFlags_None,
            width);
    }

    // The header row by hand: each column its help as a tooltip.
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (std::size_t c = 0; c < columns.size(); ++c) {
        ImGui::TableSetColumnIndex(static_cast<int>(c));
        ImGui::TableHeader(columns[c].key.c_str());
        help_tips::item(HelpPanel::Tables, column_help(table_, columns[c].key));
    }

    if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
        if (specs->SpecsCount > 0) {
            sort_column_ = specs->Specs[0].ColumnIndex;
            sort_ascending_ =
                specs->Specs[0].SortDirection != ImGuiSortDirection_Descending;
        }
    }

    for (const Row* row : ordered(current)) {
        const std::string key = TableGrid::key_of(*row);
        ImGui::TableNextRow();
        ImGui::PushID(key.c_str());
        for (std::size_t c = 0; c < columns.size(); ++c) {
            ImGui::TableSetColumnIndex(static_cast<int>(c));
            ImGui::PushID(static_cast<int>(c));
            cell(current, *row, key, static_cast<int>(c));
            ImGui::PopID();
        }
        ImGui::PopID();
        if (scroll_to_ && *scroll_to_ == key) {
            ImGui::SetScrollHereY(0.5f);
            scroll_to_.reset();
        }
    }

    ImGui::EndTable();
}

std::vector<const Row*> TablesWindow::ordered(TableGrid& current) {
    return ordered_rows(
        current, RowOrder{filter_, changed_only_, sort_column_,
                          sort_ascending_ ? SortOrder::Ascending
                                          : SortOrder::Descending});
}

void TablesWindow::cell(TableGrid& current, const Row& row,
                        const std::string& key, int c) {
    const GridColumn& column =
        current.columns().at(static_cast<std::size_t>(c));
    // The changed cells amber, a changed row's key faintly so.
    const bool changed = current.cell_changed(row, c);
    if (changed || (c == 0 && current.row_changed(row))) {
        const ImVec4 amber = changed ? ImVec4(0.85f, 0.55f, 0.1f, 0.75f)
                                     : ImVec4(0.85f, 0.55f, 0.1f, 0.3f);
        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg,
                               ImGui::GetColorU32(amber));
    }

    const CellValue& value = row.at(static_cast<std::size_t>(c));
    if (c == 0 || column.read_only) {
        if (ImGui::Selectable(column.label(value).c_str(),
                              selected_key_ && *selected_key_ == key)) {
            selected_key_ = key;
            selected_column_ = c;
        }
    } else {
        ImGui::SetNextItemWidth(-1.0f);
        edit(current, column, key, c, value);
    }

    if (ImGui::IsItemActivated() ||
        ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        selected_key_ = key;
        selected_column_ = c;
    }

    if (changed && ImGui::IsItemHovered()) {
        if (const Row* base = current.base_of(row)) {
            const std::string text =
                "base: " + column.label(base->at(static_cast<std::size_t>(c)));
            ImGui::SetTooltip("%s", text.c_str());
        } else {
            ImGui::SetTooltip("%s", "a row the base does not have");
        }
    }

    if (ImGui::BeginPopupContextItem("##cell")) {
        const bool can_revert_cell =
            changed && c > 0 && current.base_of(row) != nullptr;
        if (ImGui::MenuItem("Revert cell", nullptr, false,
                            can_revert_cell)) {
            retroeng::Log::info("Edit",
                                current.revert_cell(history(), key, c));
        }
        if (ImGui::MenuItem("Revert row", nullptr, false,
                            current.row_changed(row))) {
            retroeng::Log::info("Edit", current.revert_row(history(), key));
        }
        ImGui::EndPopup();
    }
}

void TablesWindow::edit(TableGrid& current, const GridColumn& column,
                        const std::string& key, int c,
                        const CellValue& value) {
    if (column.kind == CellKind::Choice) {
        if (!ImGui::BeginCombo("##v", column.label(value).c_str(),
                               ImGuiComboFlags_HeightLarge)) {
            return;
        }
        for (const GridChoice& choice : column.choices) {
            const bool chosen = TableGrid::same(choice.value, value);
            if (ImGui::Selectable(choice.label.c_str(), chosen) && !chosen) {
                current.set(history(), key, c, choice.value);
            }
        }
        ImGui::EndCombo();
        return;
    }

    const std::string text = TableGrid::text(value);
    char buffer[257];
    std::snprintf(buffer, sizeof buffer, "%s", text.c_str());
    const ImGuiInputTextFlags input =
        column.kind == CellKind::Text
            ? ImGuiInputTextFlags_None
            : ImGuiInputTextFlags_CharsScientific;
    CellValue parsed;
    if (ImGui::InputText("##v", buffer, sizeof buffer, input) &&
        TableGrid::try_parse(column, buffer, parsed) &&
        !TableGrid::same(parsed, value)) {
        current.set(history(), key, c, parsed);
    }
}

}  // namespace skynet::editor
