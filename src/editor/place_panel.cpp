#include "editor/place_panel.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>

#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/asset_browser.h"
#include "retroeng/platform/user_folder.h"
#include "data/game_tables.h"
#include "editor/assets_host.h"
#include "editor/editor_assets.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/game_assets.h"
#include "editor/help_tips.h"
#include "editor/outliner_panel.h"
#include "editor/place_drag.h"
#include "editor/place_list.h"
#include "editor/selection.h"
#include "editor/selection_edits.h"
#include "editor/shown_level.h"
#include "editor/trigger_graph.h"
#include "editor/view_area.h"
#include "editor/view_click.h"
#include "editor/viewport.h"
#include "formats/ais_data.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

/// The tooltip's picture, in font heights.
constexpr float tip_picture_lines = 8.0f;
/// The tooltip's text width, in font heights.
constexpr float tip_wrap_lines = 30.0f;
/// From this width (font heights) the table has a Description column; below
/// it the description is a second line under the name.
constexpr float two_columns_lines = 36.0f;
/// The characters a command line gives a meaning (';' splits, '"' quotes).
constexpr const char* command_marks = ";\"";
/// The note editor's popup.
constexpr const char* note_popup_id = "Edit note##placeNote";
/// A sprite index's record bits (index = bank << 7 | record).
constexpr int record_bits = 7;
constexpr int record_mask = (1 << record_bits) - 1;

/// "200/005": an Assets panel sprite id.
std::string sprite_id(int index) {
    char text[16];
    std::snprintf(text, sizeof text, "%03d/%03d", index >> record_bits,
                  index & record_mask);
    return text;
}

/// ImGui's InputText growing a std::string (as imgui_stdlib's).
int grow_text(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag != ImGuiInputTextFlags_CallbackResize) {
        return 0;
    }
    auto* text = static_cast<std::string*>(data->UserData);
    text->resize(static_cast<std::size_t>(data->BufTextLen));
    data->Buf = text->data();
    return 0;
}

/// The robot types that are parts of another (a live segment or a wreck
/// piece of any type, as RobotAssets lists them): their rows are dimmed.
std::set<int> segment_types() {
    std::set<int> parts;
    const auto ais = data::GameTables::ais();
    if (!ais) {
        return parts;
    }
    for (const formats::EnemyType& type : ais->types()) {
        for (const formats::EnemySegment& segment : type.segments) {
            parts.insert(segment.child_type);
        }
        for (const formats::EnemyDeathPart& wreck : type.death) {
            parts.insert(wreck.type);
        }
    }
    return parts;
}

int field_or(const PlaceItem& item, const char* name, int none) {
    const auto found = item.fields.find(name);
    return found == item.fields.end() ? none : found->second;
}

/// The Assets panel entry of an item (kind, id); null: none (markers, lights).
std::optional<std::pair<std::string, std::string>> asset_of(
    const PlaceItem& item) {
    switch (item.kind) {
        case PlaceKind::Prop: {
            const std::optional<PlaceInfoKey> key = PlaceInfo::key_of(item);
            if (!key) {
                return std::nullopt;
            }
            return std::make_pair(std::string(GameAssets::models), key->key);
        }
        case PlaceKind::Robot: {
            char id[16];
            std::snprintf(id, sizeof id, "%03d", field_or(item, "enemy", 0));
            return std::make_pair(std::string(PlacePalette::robots_kind),
                                  std::string(id));
        }
        case PlaceKind::Pickup:
        case PlaceKind::Sprite:
            return std::make_pair(std::string(GameAssets::sprites),
                                  sprite_id(field_or(item, "sprite", 0)));
        default:
            return std::nullopt;
    }
}

/// The Outliner's search that finds an item's entities on the map: a prop's
/// name, "type:37", a pickup's message, "marker Path loop", "light 200",
/// "sprite 200/5".
std::string find_text(const PlaceItem& item) {
    const std::string name = PlaceInfo::name_of(item);
    switch (item.kind) {
        case PlaceKind::Robot:
            return "type:" + std::to_string(field_or(item, "enemy", 0));
        case PlaceKind::Marker: {
            // "105 Path loop": the number is the marker type.
            const std::size_t space = name.find(' ');
            return "marker" +
                   (space == std::string::npos ? "" : name.substr(space));
        }
        case PlaceKind::Light:
            return "light " + std::to_string(field_or(item, "light", 0));
        case PlaceKind::Sprite: {
            const std::optional<PlaceInfoKey> key = PlaceInfo::key_of(item);
            return key ? "sprite " + key->key : name;
        }
        default:
            return name;
    }
}

/// The notes beside the preferences; null: this run writes no preferences.
std::optional<std::string> notes_path(
    const std::optional<std::string>& prefs_path) {
    if (!prefs_path) {
        return std::nullopt;
    }
    const std::filesystem::path folder =
        std::filesystem::u8path(*prefs_path).parent_path();
    return (folder / PlaceInfo::notes_name).u8string();
}

/// A palette row's help: a marker's own ("Path loop"), an arrival set's, a
/// prop's or a robot's.
const ItemHelp* item_help(const PlaceItem& item) {
    switch (item.kind) {
        case PlaceKind::Marker: {
            const ItemHelp* own = help_texts::find(HelpPanel::Place, item.label);
            return own != nullptr || item.label.rfind("Arrival set", 0) != 0
                       ? own
                       : help_texts::find(HelpPanel::Place, "arrival");
        }
        case PlaceKind::Prop:
            return help_texts::find(HelpPanel::Place, "prop");
        case PlaceKind::Robot:
            return help_texts::find(HelpPanel::Place, "robot");
        default:
            return nullptr;
    }
}

}  // namespace

PlacePanel::PlacePanel(EditorSession& session, ShownLevel& shown,
                       Selection& selection, EditorLayout& layout,
                       ViewPicker& picker, Viewport& viewport, ViewClick& click,
                       SelectionEdits& edits, PlaceDrag& place_drag,
                       const EditorPrefs& prefs, EditorAssets& assets,
                       OutlinerPanel& outliner,
                       const std::optional<std::string>& prefs_path)
    : session_(session),
      shown_(shown),
      selection_(selection),
      layout_(layout),
      viewport_(viewport),
      click_(click),
      edits_(edits),
      place_drag_(place_drag),
      prefs_(prefs),
      list_(session, shown, selection, picker, click),
      assets_(assets),
      outliner_(outliner) {
    info_.load(retroeng::path_join(retroeng::platform::executable_folder(),
                                   PlaceInfo::descriptions_name),
               notes_path(prefs_path));
}

void PlacePanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    if (!layout_.begin_panel(EditorPanel::Place)) {
        ImGui::End();
        return;
    }
    help_tips::window(HelpPanel::Place);

    if (!shown_.layer()) {
        ImGui::TextDisabled("Open a mission to place things on its level.");
    } else {
        tabs();
    }
    ImGui::End();
}

bool PlacePanel::arm(const std::string& spec) {
    const PlaceArm armed = list_.arm(spec);

    // A palette named (matched or not) is the tab to show.
    if (armed != PlaceArm::NoPalette) {
        place_tab_forced_ = true;
    }
    return armed == PlaceArm::Armed;
}

std::optional<int> PlacePanel::place_at(float x, float y, float width,
                                        float height) {
    return list_.place_at(x, y, width, height);
}

PlaceKind PlacePanel::kind() const { return list_.kind(); }

void PlacePanel::keys() {
    if (!viewport_.keys()) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        edits_.remove();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        click_.armed.reset();
        click_.link_from.reset();
    }
}

void PlacePanel::tab_from_prefs() {
    // The Place panel's tab follows the preference once, as --place does; the
    // tab bar otherwise opens on its first tab.
    if (list_.kind() != prefs_.place_tab) {
        list_.set_kind(prefs_.place_tab);
        place_tab_forced_ = true;
    }
}

void PlacePanel::tabs() {
    if (ImGui::BeginTabBar("placeKinds")) {
        for (const PlaceKind kind : PlaceList::kinds) {
            const bool forced = place_tab_forced_ && kind == list_.kind();
            if (ImGui::BeginTabItem(PlaceList::tab_name(kind), nullptr,
                                    forced ? ImGuiTabItemFlags_SetSelected
                                           : ImGuiTabItemFlags_None)) {
                if (place_tab_forced_) {
                    // Until the forced tab is the open one, another tab's
                    // selection changes nothing.
                    place_tab_forced_ = kind != list_.kind();
                } else if (list_.kind() != kind) {
                    list_.set_kind(kind);
                }
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }

    ImGui::SetNextItemWidth(-1.0f);
    char filter[64];
    std::snprintf(filter, sizeof(filter), "%s", list_.filter().c_str());
    if (ImGui::InputTextWithHint("##placeFilter",
                                 "filter: name, description, note", filter,
                                 sizeof(filter))) {
        list_.set_filter(filter);
    }

    // The hint wraps in a narrow panel: the list leaves it its lines.
    const std::string hint = list_.hint();
    const float wrap = ImGui::GetContentRegionAvail().x;
    const float hint_height =
        ImGui::CalcTextSize(hint.c_str(), nullptr, false, wrap).y;
    const float list_height =
        std::max(60.0f, ImGui::GetContentRegionAvail().y - hint_height -
                            ImGui::GetFrameHeightWithSpacing() * 1.6f);
    table(list_height);
    note_popup();

    if (!click_.armed) {
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    }
    ImGui::TextWrapped("%s", hint.c_str());
    if (!click_.armed) {
        ImGui::PopStyleColor();
    }

    std::string instance;
    const formats::MapEntity* entity = nullptr;
    const bool selected = selection_.entity(instance, entity);
    ImGui::BeginDisabled(!selected);
    if (ImGui::Button("Delete (Del)")) {
        edits_.remove();
    }
    help_tips::item(HelpPanel::Place, "Delete (Del)");
    ImGui::SameLine();
    if (ImGui::Button("Duplicate (Ctrl+D)")) {
        edits_.duplicate();
    }
    help_tips::item(HelpPanel::Place, "Duplicate (Ctrl+D)");
    ImGui::EndDisabled();
}

void PlacePanel::table(float height) {
    const std::vector<const PlaceItem*> items = list_.shown_items(info_);
    const ImGuiStyle& style = ImGui::GetStyle();
    const float font = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x;

    // Wide: Name sized to the longest name, Description wrapped beside it.
    // Narrow (the left column): the description a dimmed line under the name.
    float name_width = font;
    for (const PlaceItem* item : items) {
        name_width = std::max(
            name_width,
            ImGui::CalcTextSize(PlaceInfo::name_of(*item).c_str()).x);
    }
    const bool wide = width >= font * two_columns_lines;
    const float text_width =
        wide ? width - name_width - style.CellPadding.x * 4.0f -
                   style.ScrollbarSize
             : 0.0f;

    constexpr ImGuiTableFlags flags =
        ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersInnerV |
        ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("placeTable", wide ? 2 : 1, flags,
                           ImVec2(0.0f, height))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    if (wide) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed,
                                name_width);
        ImGui::TableSetupColumn("Description",
                                ImGuiTableColumnFlags_WidthStretch);
    } else {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
    }

    // The headers one by one: each has its help.
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::TableSetColumnIndex(0);
    ImGui::TableHeader(wide ? "Name" : "Name / description");
    help_tips::item(HelpPanel::Place, "Name");
    if (wide) {
        ImGui::TableSetColumnIndex(1);
        ImGui::TableHeader("Description");
        help_tips::item(HelpPanel::Place, "Description");
    }

    const std::set<int> parts = list_.kind() == PlaceKind::Robot
                                    ? segment_types()
                                    : std::set<int>();
    int index = 0;
    for (const PlaceItem* item : items) {
        const std::string name = PlaceInfo::name_of(*item);
        const std::string note = info_.note(*item);
        const std::string description = info_.description(*item);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);

        // The text's height at the width it wraps to (narrow: this cell's).
        const float wrap_width =
            wide ? text_width : ImGui::GetContentRegionAvail().x;
        const float text_height =
            (note.empty() ? 0.0f
                          : ImGui::CalcTextSize(note.c_str(), nullptr, false,
                                                wrap_width)
                                .y) +
            (description.empty()
                 ? 0.0f
                 : ImGui::CalcTextSize(description.c_str(), nullptr, false,
                                       wrap_width)
                       .y);
        const float line = ImGui::GetTextLineHeight();
        const float row_height =
            wide ? std::max(line, text_height) : line + text_height;

        ImGui::PushID(index++);
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const bool picked = ImGui::Selectable(
            "##placeRow", list_.armed(*item),
            ImGuiSelectableFlags_SpanAllColumns |
                ImGuiSelectableFlags_AllowDoubleClick |
                ImGuiSelectableFlags_AllowOverlap,
            ImVec2(0.0f, row_height));
        if (picked) {
            list_.toggle(*item);
        }

        // A double click toggles twice (armed as before) and edits the note.
        if (picked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            note_item_ = *item;
            note_text_ = note;
            note_failed_ = false;
            note_open_ = true;
        }
        row_tip(*item);
        row_menu(*item);
        const PlaceItem copy = *item;
        place_drag_.source([copy] { return std::optional<PlaceItem>(copy); });
        ImGui::PopID();

        // The row's text over its selectable: a robot part's name dimmed;
        // the note in the text colour, the built-in description dimmed.
        ImGui::SetCursorScreenPos(top);
        const bool part =
            item->kind == PlaceKind::Robot &&
            parts.count(field_or(*item, "enemy", -1)) != 0;
        if (part) {
            ImGui::TextDisabled("%s", name.c_str());
        } else {
            ImGui::TextUnformatted(name.c_str());
        }
        if (wide) {
            ImGui::TableSetColumnIndex(1);
        }
        ImGui::PushTextWrapPos(0.0f);
        if (!note.empty()) {
            ImGui::TextUnformatted(note.c_str());
        }
        if (!description.empty()) {
            ImGui::TextDisabled("%s", description.c_str());
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::EndTable();
}

void PlacePanel::row_tip(const PlaceItem& item) {
    help_tips::item(HelpPanel::Place, item_help(item));
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        return;
    }

    // Laid under the row's help (help_tips' tooltip, when it has one).
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * tip_wrap_lines);
    const std::optional<std::pair<std::string, std::string>> asset =
        asset_of(item);
    AssetsHost* host = asset ? assets_.ready() : nullptr;
    if (host != nullptr) {
        const float side = ImGui::GetFontSize() * tip_picture_lines;
        const retroeng::editor::AssetEntry entry(asset->first, asset->second,
                                                 asset->second);
        for (retroeng::editor::AssetSource* source : host->sources()) {
            const std::vector<std::string> kinds = source->kinds();
            if (std::find(kinds.begin(), kinds.end(), asset->first) ==
                kinds.end()) {
                continue;
            }
            if (source->draw_thumbnail(entry, retroeng::Vec2{side, side})) {
                break;
            }
        }
    }

    ImGui::TextUnformatted(item.label.c_str());
    const std::string line = stats(item);
    if (!line.empty()) {
        ImGui::TextUnformatted(line.c_str());
    }
    const std::string description = info_.description(item);
    const std::string note = info_.note(item);
    if (!note.empty()) {
        ImGui::Text("Note: %s", note.c_str());
    }
    if (!description.empty()) {
        ImGui::TextDisabled("%s", description.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

std::string PlacePanel::stats(const PlaceItem& item) const {
    int hit_points = 0;
    int act = field_or(item, "act", 0);

    // A prop's from the map's per-name defaults, as the game resolves them.
    const int name_index = field_or(item, "nameIndex", -1);
    const std::optional<std::string> layer = shown_.layer();
    if (item.kind == PlaceKind::Prop && name_index >= 0 && layer &&
        session_.doc() != nullptr) {
        const formats::MapFile& map = session_.doc()->map(*layer);
        const auto found = map.defaults().find(name_index);
        if (found != map.defaults().end()) {
            hit_points = found->second.hit_points;
            act = found->second.link ? found->second.link->act_type : 0;
        }
    }

    std::string line;
    if (hit_points > 0) {
        line = "hp " + std::to_string(hit_points);
    }
    if (act > 0) {
        line += (line.empty() ? "" : "  ") + std::string("act: ") +
                TriggerChains::act_title(act);
    }
    return line;
}

void PlacePanel::row_menu(const PlaceItem& item) {
    if (!ImGui::BeginPopupContextItem("placeRowMenu")) {
        return;
    }

    // An id with a command's marks (';', '"') never reaches the command line.
    const std::optional<std::pair<std::string, std::string>> asset =
        asset_of(item);
    const bool selectable =
        asset && asset->second.find_first_of(command_marks) == std::string::npos;
    if (ImGui::MenuItem("Show in Assets", nullptr, false, selectable)) {
        // As the MCP's "asset.select": the entry selected, the panel shown.
        assets_.run_command("asset.select " + asset->first + " \"" +
                            asset->second + "\"");
    }
    help_tips::item(HelpPanel::Place, "Show in Assets");

    if (ImGui::MenuItem("Edit note")) {
        note_item_ = item;
        note_text_ = info_.note(item);
        note_failed_ = false;
        note_open_ = true;
    }
    help_tips::item(HelpPanel::Place, "Edit note");

    if (ImGui::MenuItem("Find on this map")) {
        outliner_.find(find_text(item));
    }
    help_tips::item(HelpPanel::Place, "Find on this map");

    if (ImGui::MenuItem("Place where the camera looks")) {
        const ViewArea area = viewport_.area();
        list_.place_ahead(item, area.size.x, area.size.y);
    }
    help_tips::item(HelpPanel::Place, "Place where the camera looks");
    ImGui::EndPopup();
}

void PlacePanel::note_popup() {
    if (note_open_) {
        ImGui::OpenPopup(note_popup_id);
        note_open_ = false;
    }
    if (!ImGui::BeginPopup(note_popup_id)) {
        return;
    }
    if (!note_item_) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::TextUnformatted(PlaceInfo::name_of(*note_item_).c_str());
    const std::string description = info_.description(*note_item_);
    if (!description.empty()) {
        ImGui::TextDisabled("%s", description.c_str());
    }

    // Enter saves, Esc (or a click outside) drops the edit.
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 24.0f);
    const bool entered = ImGui::InputTextWithHint(
        "##noteText", "your note (empty: the description)", note_text_.data(),
        note_text_.capacity() + 1,
        ImGuiInputTextFlags_EnterReturnsTrue |
            ImGuiInputTextFlags_CallbackResize,
        grow_text, &note_text_);
    help_tips::item(HelpPanel::Place, "note");

    std::optional<std::string> saved;
    if (entered || ImGui::Button("Save")) {
        saved = note_text_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        saved = std::string();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        note_item_.reset();
        ImGui::CloseCurrentPopup();
    }

    // A note not written stays in the editor (the Log says why).
    if (saved) {
        if (info_.set_note(*note_item_, *saved)) {
            note_item_.reset();
            ImGui::CloseCurrentPopup();
        } else {
            retroeng::Log::warn("Edit", "The note was not saved");
            note_failed_ = true;
        }
    }
    if (note_failed_) {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                           "Not saved: see the Log.");
    }
    ImGui::EndPopup();
}

}  // namespace skynet::editor
