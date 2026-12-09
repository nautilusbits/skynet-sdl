#include "editor/outliner_panel.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <set>

#include <imgui.h>

#include "retroeng/core/math.h"
#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/editor_session.h"
#include "editor/help_tips.h"
#include "editor/editor_world.h"
#include "editor/mission_opener.h"
#include "editor/outliner_states.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/trigger_graph_panel.h"
#include "formats/bytes.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"

namespace skynet::editor {

namespace {

// An eye or lock icon's width, in text lines.
constexpr float icon_width = 1.4f;
constexpr float pi = 3.14159265358979323846f;
const ImVec4 chip_on{0.26f, 0.59f, 0.98f, 0.8f};

/// Whether every key of `keys` is in `all`.
bool holds_all(const std::set<int>& all, const std::set<int>& keys) {
    return std::all_of(keys.begin(), keys.end(),
                       [&](int key) { return all.count(key) != 0; });
}

/// An eye (struck through when hidden) or a padlock (closed when locked),
/// drawn; true when clicked.
bool flag_icon(const std::string& id, EntityFlag flag, bool on) {
    const float h = ImGui::GetTextLineHeight();
    const bool clicked =
        ImGui::InvisibleButton(id.c_str(), ImVec2(h * icon_width, h));
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float r = h * 0.3f;
    const bool lit = flag == EntityFlag::Hidden ? !on : on;
    const ImU32 colour = ImGui::GetColorU32(
        lit || ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (flag == EntityFlag::Hidden) {
        // The eye: an almond of two arcs, the pupil; a stroke across when
        // hidden.
        draw->PathArcTo(ImVec2(center.x, center.y + r * 1.5f), r * 2.5f,
                        -pi * 0.78f, -pi * 0.22f);
        draw->PathArcTo(ImVec2(center.x, center.y - r * 1.5f), r * 2.5f,
                        pi * 0.22f, pi * 0.78f);
        draw->PathStroke(colour, 1.2f, ImDrawFlags_Closed);
        draw->AddCircleFilled(center, r * 0.55f, colour);
        if (on) {
            draw->AddLine(ImVec2(min.x + 1.0f, max.y - 1.0f),
                          ImVec2(max.x - 1.0f, min.y + 1.0f), colour, 1.5f);
        }
    } else {
        // The padlock: a body and its shackle, lifted open when unlocked.
        const ImVec2 body(r, r * 0.8f);
        draw->AddRectFilled(ImVec2(center.x - body.x, center.y),
                            ImVec2(center.x + body.x, center.y + body.y * 1.4f),
                            colour, 1.0f);
        const float lift = on ? 0.0f : r * 0.5f;
        draw->PathArcTo(ImVec2(center.x, center.y - lift), r * 0.65f, pi,
                        pi * 2.0f);
        draw->PathStroke(colour, 1.5f, ImDrawFlags_None);
    }

    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", flag == EntityFlag::Hidden
                                    ? (on ? "Show" : "Hide")
                                    : (on ? "Unlock" : "Lock"));
    }
    return clicked;
}

/// The eye and the lock of a row or a group, each a click to toggle (one undo
/// step).
void flag_row(const std::string& id, const std::string& layer,
              OutlinerStates& states, const std::set<int>& keys, bool hidden,
              bool locked) {
    if (flag_icon("##h" + id, EntityFlag::Hidden, hidden)) {
        states.set(layer, keys, EntityFlag::Hidden,
                   hidden ? FlagValue::Off : FlagValue::On);
    }

    ImGui::SameLine(0.0f, 2.0f);
    if (flag_icon("##l" + id, EntityFlag::Locked, locked)) {
        states.set(layer, keys, EntityFlag::Locked,
                   locked ? FlagValue::Off : FlagValue::On);
    }

    ImGui::SameLine();
}

/// A deathmatch arena's name from NETLEVEL.PRS (the built-in list without it).
std::string arena_name(formats::GameData* data, int map) {
    std::vector<formats::NetLevel> levels;
    if (data != nullptr) {
        if (const std::optional<std::vector<std::uint8_t>> bytes =
                data->read_loose(formats::NetLevelList::file_name)) {
            levels = formats::NetLevelList::parse(formats::ByteSpan{*bytes});
        }
    }
    if (levels.empty()) {
        levels = formats::NetLevelList::built_in();
    }
    return formats::NetLevelList::for_map(levels, map).name;
}

}  // namespace

OutlinerPanel::OutlinerPanel(EditorSession& session, ShownLevel& shown,
                             Selection& selection, MissionOpener& opener,
                             EditorLayout& layout, TriggerGraphPanel& graph)
    : session_(session),
      shown_(shown),
      selection_(selection),
      opener_(opener),
      layout_(layout),
      graph_(graph) {}

void OutlinerPanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    const bool begun = layout_.begin_panel(EditorPanel::Outliner);
    if (begun) {
        help_tips::window(HelpPanel::Outliner);
    }
    if (begun && session_.world() != nullptr) {
        if (session_.arena_open()) {
            ImGui::TextUnformatted(
                ("Arena " +
                 missions::MissionFile::map_name(
                     session_.current_open().number) +
                 ": " +
                 arena_name(session_.data(), session_.current_open().number))
                    .c_str());
        } else {
            ImGui::TextUnformatted(
                ("Mission " +
                 std::to_string(session_.world()->mission().number()) + " (" +
                 missions::MissionFile::game_name(
                     session_.world()->mission().game()) +
                 ")")
                    .c_str());
        }

        filter_bar(ImGui::GetContentRegionAvail().x);
        ImGui::Separator();

        if (ImGui::BeginChild("outlinerTree", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Borders)) {
            std::optional<std::string> show_instance;

            // An entity's row: its eye and lock, then its label (hidden ones
            // dimmed); a click selects, a Ctrl+click adds or takes out, a
            // double click flies there.
            const auto entity_row = [this](const std::string& instance,
                                           const std::string& layer,
                                           OutlinerStates* states,
                                           const formats::MapFile& map,
                                           const formats::MapEntity& e,
                                           bool reveal_here) {
                const OutlinerItem row{instance, e.file_offset};
                const std::string key = std::to_string(e.file_offset);
                const bool hidden =
                    states != nullptr &&
                    states->has(layer, e.file_offset, EntityFlag::Hidden);
                if (states != nullptr) {
                    flag_row(
                        instance + "." + key, layer, *states,
                        std::set<int>{e.file_offset}, hidden,
                        states->has(layer, e.file_offset, EntityFlag::Locked));
                }

                if (hidden) {
                    ImGui::PushStyleColor(
                        ImGuiCol_Text,
                        ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
                }

                const bool selected =
                    selection_.primary() && *selection_.primary() == row;
                const bool in_extra =
                    std::find(selection_.extra().begin(),
                              selection_.extra().end(),
                              row) != selection_.extra().end();
                const std::string label =
                    EditorWorld::label(map, e) + "###e" + instance + "." + key;
                if (ImGui::Selectable(label.c_str(), selected || in_extra) &&
                    !selection_.add(row)) {
                    selection_.set_primary(row);
                    selection_.clear_extra();
                }
                help_tips::item(HelpPanel::Outliner, "entity");

                graph_.drag_source(instance, map, e);
                if (hidden) {
                    ImGui::PopStyleColor();
                }

                if (reveal_here && selection_.primary() &&
                    *selection_.primary() == row) {
                    ImGui::SetScrollHereY(0.5f);
                    selection_.revealed();
                }

                if (ImGui::IsItemHovered() &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    opener_.fly_to(row);
                }
            };

            // An instance's kind groups: the members the filter lets through,
            // an eye and a lock before each.
            const auto instance_groups = [this, &entity_row](
                                             const std::string& instance,
                                             const std::string& layer,
                                             const formats::MapFile& map,
                                             bool reveal_here) {
                OutlinerStates* states = nullptr;
                if (session_.doc() != nullptr) {
                    const std::vector<std::string>& layers =
                        session_.doc()->layers();
                    if (std::find(layers.begin(), layers.end(), layer) !=
                        layers.end()) {
                        states = &session_.doc()->outliner();
                    }
                }

                std::optional<EntityKind> reveal_kind;
                if (reveal_here && selection_.primary()) {
                    if (const formats::MapEntity* picked =
                            map.try_get_entity_at(
                                selection_.primary()->entity)) {
                        reveal_kind = EditorWorld::kind_of(*picked);
                    }
                }

                for (EntityKind kind : EditorWorld::kinds()) {
                    const std::vector<formats::MapEntity>& entities =
                        session_.world()->entities(instance, kind);
                    std::vector<formats::MapEntity> filtered;
                    const std::vector<formats::MapEntity>* members = &entities;
                    if (outliner_filter_.is_active()) {
                        filtered = outliner_filter_.matching(map, entities);
                        members = &filtered;
                    }
                    if (members->empty()) {
                        continue;
                    }

                    const std::string id = instance + "." + kind_name(kind);
                    if (states != nullptr) {
                        std::set<int> keys;
                        for (const formats::MapEntity& e : *members) {
                            keys.insert(e.file_offset);
                        }
                        const std::set<int>& hidden =
                            states->of(layer, EntityFlag::Hidden);
                        const std::set<int>& locked =
                            states->of(layer, EntityFlag::Locked);
                        flag_row("g" + id, layer, *states, keys,
                                 holds_all(hidden, keys),
                                 holds_all(locked, keys));
                    }

                    const std::string count =
                        members->size() == entities.size()
                            ? std::to_string(entities.size())
                            : std::to_string(members->size()) + "/" +
                                  std::to_string(entities.size());

                    // After the icons: SetNextItemOpen is for the next
                    // item.
                    if ((reveal_kind && *reveal_kind == kind) ||
                        (outliner_open_ && outliner_filter_.is_active() &&
                         shown_.instance() && *shown_.instance() == instance)) {
                        ImGui::SetNextItemOpen(true);
                    }

                    const std::string label =
                        kind_name(kind) + " (" + count + ")###k" + id;
                    const bool open = ImGui::TreeNodeEx(
                        label.c_str(), ImGuiTreeNodeFlags_OpenOnArrow |
                                           ImGuiTreeNodeFlags_SpanAvailWidth);
                    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                        select_all(instance, layer, *members);
                    }

                    if (!open) {
                        continue;
                    }

                    for (const formats::MapEntity& e : *members) {
                        entity_row(instance, layer, states, map, e,
                                   reveal_kind && *reveal_kind == kind);
                    }

                    ImGui::TreePop();
                }
            };

            for (const retroeng::WorldInstance& instance :
                 session_.world()->world().instances()) {
                const OutlinerItem item{instance.id, -1};
                const bool reveal_here =
                    selection_.reveal() && selection_.primary() &&
                    !selection_.primary()->is_instance() &&
                    selection_.primary()->instance == instance.id;
                if (reveal_here ||
                    (outliner_open_ && outliner_filter_.is_active() &&
                     shown_.instance() && *shown_.instance() == instance.id)) {
                    ImGui::SetNextItemOpen(true);
                }

                const bool shown =
                    shown_.instance() && *shown_.instance() == instance.id;
                ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                           ImGuiTreeNodeFlags_SpanAvailWidth;
                if (selection_.primary() && *selection_.primary() == item) {
                    flags |= ImGuiTreeNodeFlags_Selected;
                }
                if (shown) {
                    flags |= ImGuiTreeNodeFlags_DefaultOpen;
                }
                const std::string label = instance.id + "  " +
                                          missions::MissionFile::map_name(
                                              EditorWorld::map_of(instance)) +
                                          (shown ? "  (shown)" : "") + "###i" +
                                          instance.id;
                const bool open = ImGui::TreeNodeEx(label.c_str(), flags);
                help_tips::item(HelpPanel::Outliner, "instance");
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                    selection_.set_primary(item);
                }

                if (ImGui::IsItemHovered() &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    show_instance = instance.id;
                }

                if (!open) {
                    continue;
                }

                if (const formats::MapFile* map =
                        session_.world()->map(instance.id)) {
                    instance_groups(instance.id, instance.layer, *map,
                                    reveal_here);
                } else {
                    ImGui::TextDisabled("%s", "the map does not load");
                }

                ImGui::TreePop();
            }

            selection_.revealed();
            outliner_open_ = false;
            if (show_instance &&
                (!shown_.instance() || *shown_.instance() != *show_instance)) {
                opener_.show_next(*show_instance);
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void OutlinerPanel::find(const std::string& text) {
    outliner_text_ = text;
    outliner_filter_.set_text(outliner_text_);
    outliner_open_ = true;
}

void OutlinerPanel::filter_bar(float width) {
    char text[128];
    std::snprintf(text, sizeof text, "%s", outliner_text_.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputTextWithHint("##outlinerFilter",
                                 "search: name, type, act:N, @key", text,
                                 sizeof text)) {
        outliner_text_ = text;
        outliner_filter_.set_text(outliner_text_);
        outliner_open_ = true;
    }
    help_tips::item(HelpPanel::Outliner, "search");

    const float right = ImGui::GetCursorScreenPos().x + width;
    bool first = true;
    for (EntityKind kind : EditorWorld::kinds()) {
        const std::string label = kind_name(kind);
        const float chip_width = ImGui::CalcTextSize(label.c_str()).x +
                                 ImGui::GetStyle().FramePadding.x * 2.0f;
        if (!first && ImGui::GetItemRectMax().x +
                              ImGui::GetStyle().ItemSpacing.x + chip_width <
                          right) {
            ImGui::SameLine();
        }

        first = false;
        const bool on = outliner_filter_.kinds().count(kind) != 0;
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, chip_on);
        }

        if (ImGui::SmallButton((label + "##chip").c_str())) {
            std::set<EntityKind>& kinds = outliner_filter_.kinds();
            const auto found = kinds.find(kind);
            if (found == kinds.end()) {
                kinds.insert(kind);
            } else {
                kinds.erase(found);
            }
            outliner_open_ = true;
        }

        if (on) {
            ImGui::PopStyleColor();
        }
    }

    if (!shown_.instance()) {
        return;
    }
    const formats::MapFile* map =
        session_.world() != nullptr ? session_.world()->map(*shown_.instance())
                                    : nullptr;
    if (map == nullptr) {
        return;
    }

    const int all = static_cast<int>(map->entities().size());
    int matching = all;
    if (outliner_filter_.is_active()) {
        matching = 0;
        for (const formats::MapEntity& e : map->entities()) {
            if (outliner_filter_.matches(*map, e)) {
                ++matching;
            }
        }
    }

    ImGui::TextDisabled("%d of %d on %s", matching, all,
                        shown_.instance()->c_str());
    help_tips::item(HelpPanel::Outliner, "count");
    ImGui::SameLine();
    ImGui::BeginDisabled(matching == 0);
    if (ImGui::SmallButton("Select all matching")) {
        const std::optional<std::string> layer = shown_.layer();
        if (layer) {
            select_all(*shown_.instance(), *layer, map->entities());
        }
    }
    ImGui::EndDisabled();
}

int OutlinerPanel::select_all(const std::string& instance,
                              const std::string& layer,
                              const std::vector<formats::MapEntity>& entities) {
    if (!session_.world() || !session_.world()->map(instance)) {
        return 0;
    }

    const formats::MapFile& map = *session_.world()->map(instance);
    std::set<int> skip;
    if (session_.doc() && std::find(session_.doc()->layers().begin(),
                                    session_.doc()->layers().end(),
                                    layer) != session_.doc()->layers().end()) {
        skip = session_.doc()->outliner().unpickable(layer);
    }

    const std::vector<int> keys =
        outliner_filter_.selection(map, entities, skip);
    if (keys.empty()) {
        return 0;
    }

    selection_.set(instance, keys);
    return static_cast<int>(keys.size());
}

}  // namespace skynet::editor
