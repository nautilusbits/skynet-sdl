#include "editor/selection_edits.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/help_tips.h"
#include "editor/editor_world.h"
#include "editor/place_palette.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/view_area.h"
#include "editor/view_picker.h"
#include "editor/viewport.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

using retroeng::Vec2;
using retroeng::Vec3;

/// Runs an edit, a value out of the map's range logged rather than thrown (the
/// C# partials' Try).
template <typename Body>
void try_edit(Body&& body) {
    try {
        body();
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", e.what());
    }
}

std::string keys_text(const std::vector<int>& keys) {
    std::string text;
    for (const int key : keys) {
        if (!text.empty()) {
            text += ' ';
        }
        text += '@' + std::to_string(key);
    }
    return text;
}

}  // namespace

SelectionEdits::SelectionEdits(EditorSession& session, ShownLevel& shown,
                               Selection& selection, ViewPicker& picker,
                               Viewport& viewport, const EditorPrefs& prefs)
    : session_(session),
      shown_(shown),
      selection_(selection),
      picker_(picker),
      viewport_(viewport),
      prefs_(prefs) {}

void SelectionEdits::remove() {
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    if (!selection_.entity(instance, entity) || entity == nullptr) {
        return;
    }
    const std::optional<std::string> layer = session_.layer_of(instance);
    if (!layer || !session_.doc()) {
        return;
    }

    session_.doc()->end_drag();
    try {
        session_.doc()->delete_entity(*layer, entity->file_offset);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", std::string("Delete: ") + e.what());
        return;
    }
    selection_.select(OutlinerItem{instance});
    retroeng::Log::info("Edit", "Deleted " + *layer + " @" +
                                    std::to_string(entity->file_offset));
}

void SelectionEdits::duplicate() {
    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty()) {
        return;
    }

    session_.doc()->end_drag();
    std::vector<int> copies;
    try_edit([&] {
        copies = EntityClipboard::duplicate(
            *session_.doc(), layer, keys,
            Position{PlacePalette::duplicate_offset, 0, 0}, DuplicateStep::Own);
    });
    selection_.select_keys(copies);
    retroeng::Log::info(
        "Edit", "Duplicated " + keys_text(keys) + " as " + keys_text(copies));
}

void SelectionEdits::drop_to_floor() {
    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty()) {
        return;
    }

    bool moved = false;
    try_edit([&] {
        moved = EntityArrange::drop(
            *session_.doc(), layer, keys,
            [this](const formats::MapEntity& entity,
                   const Vec3& feet) -> std::optional<float> {
                const float floor = picker_.floor_at(feet, entity.file_offset);
                if (std::isnan(floor)) {
                    return std::nullopt;
                }
                return floor;
            },
            [this](const formats::MapEntity& entity) {
                return picker_.foot_depth(entity);
            });
    });
    retroeng::Log::info(
        "Edit", moved
                    ? "Dropped " + std::to_string(keys.size()) + " to the floor"
                    : "Drop to floor: nothing under it or already down");
}

void SelectionEdits::menu_items(bool selected) {
    if (ImGui::MenuItem("Copy", "Ctrl+C", false, selected)) {
        copy_selection();
    }
    if (ImGui::MenuItem("Cut", "Ctrl+X", false, selected)) {
        cut_selection();
    }
    if (ImGui::MenuItem("Paste", "Ctrl+V", false, clipboard_.has_value())) {
        paste(PasteAt::Cursor);
    }
    if (ImGui::MenuItem("Paste in place", "Ctrl+Shift+V", false,
                        clipboard_.has_value())) {
        paste(PasteAt::Same);
    }
    help_tips::item(HelpPanel::Menus, "Paste in place");

    if (!ImGui::BeginMenu("Arrange", selected)) {
        return;
    }

    if (ImGui::MenuItem("Drop to floor", "End")) {
        drop_to_floor();
    }
    if (ImGui::MenuItem(help_texts::label(HelpPanel::Menus, "Snap to grid"))) {
        arrange(ArrangeAction::SnapToGrid, ArrangeAxis::X);
    }
    help_tips::item(HelpPanel::Menus, "Snap to grid");

    constexpr ArrangeAxis axes[3] = {ArrangeAxis::X, ArrangeAxis::Y,
                                     ArrangeAxis::Z};
    constexpr const char* axis_names[3] = {"X", "Y", "Z"};
    constexpr const char* alignment_names[3] = {"min", "centre", "max"};
    constexpr ArrangeAction actions[3] = {ArrangeAction::AlignMin,
                                          ArrangeAction::AlignCentre,
                                          ArrangeAction::AlignMax};
    for (std::size_t i = 0; i < 3; ++i) {
        ImGui::Separator();
        for (std::size_t j = 0; j < 3; ++j) {
            const std::string label = std::string("Align ") + axis_names[i] +
                                      " " + alignment_names[j];
            if (ImGui::MenuItem(label.c_str())) {
                arrange(actions[j], axes[i]);
            }
            help_tips::item(HelpPanel::Menus, "Align");
        }
        const std::string label = std::string("Distribute ") + axis_names[i];
        if (ImGui::MenuItem(label.c_str())) {
            arrange(ArrangeAction::Distribute, axes[i]);
        }
    }
    ImGui::EndMenu();
}

void SelectionEdits::keys() {
    ImGuiIO& io = ImGui::GetIO();
    if (!viewport_.keys() || !io.KeyCtrl) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
        copy_selection();
    } else if (ImGui::IsKeyPressed(ImGuiKey_X, false)) {
        cut_selection();
    } else if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
        paste(io.KeyShift ? PasteAt::Same : PasteAt::Cursor);
    } else if (ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        duplicate();
    }
}

void SelectionEdits::copy_selection() {
    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty()) {
        return;
    }

    std::optional<EntityClipboard> clip =
        EntityClipboard::copy(*session_.doc(), layer, keys);
    if (!clip) {
        return;
    }
    clipboard_ = std::move(clip);
    retroeng::Log::info("Edit", "Copied " +
                                    std::to_string(clipboard_->items().size()) +
                                    " of " + layer);
}

void SelectionEdits::cut_selection() {
    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty()) {
        return;
    }

    session_.doc()->end_drag();
    std::optional<EntityClipboard> clip;
    try_edit(
        [&] { clip = EntityClipboard::cut(*session_.doc(), layer, keys); });
    if (!clip) {
        return;
    }
    clipboard_ = std::move(clip);
    selection_.select(OutlinerItem{*shown_.instance()});
    retroeng::Log::info(
        "Edit",
        "Cut " + std::to_string(clipboard_->items().size()) + " of " + layer);
}

void SelectionEdits::paste(PasteAt where) {
    const std::optional<std::string> layer = shown_.layer();
    if (!clipboard_ || !layer || session_.doc() == nullptr) {
        return;
    }

    Position move;
    if (where == PasteAt::Cursor) {
        // The keyboard pastes under the pointer; the menu (the view not
        // hovered while it is open) at the view's centre, as the C# does.
        Vec2 point = viewport_.mouse();
        if (!viewport_.hovered()) {
            const ViewArea area = viewport_.area();
            point = Vec2{area.size.x * 0.5f, area.size.y * 0.5f};
        }
        if (const std::optional<Vec3> ground = picker_.ground_under(point)) {
            move = clipboard_->move_to(*ground);
        }
    }

    session_.doc()->end_drag();
    std::vector<int> keys;
    try_edit([&] { keys = clipboard_->paste(*session_.doc(), *layer, move); });
    session_.doc()->end_drag();
    selection_.select_keys(keys);
    char line[256];
    std::snprintf(line, sizeof(line), "Pasted %zu into %s moved %d, %d, %d",
                  keys.size(), layer->c_str(), move.x, move.y, move.z);
    retroeng::Log::info("Edit", line);
}

void SelectionEdits::arrange(ArrangeAction action, ArrangeAxis axis) {
    if (action == ArrangeAction::DropToFloor) {
        drop_to_floor();
        return;
    }

    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty()) {
        return;
    }

    switch (action) {
        case ArrangeAction::SnapToGrid:
            try_edit([&] {
                EntityArrange::snap_to_grid(*session_.doc(), layer, keys,
                                            prefs_.grid_size);
            });
            break;
        case ArrangeAction::AlignMin:
            try_edit([&] {
                EntityArrange::align(*session_.doc(), layer, keys, axis,
                                     AlignTo::Min);
            });
            break;
        case ArrangeAction::AlignCentre:
            try_edit([&] {
                EntityArrange::align(*session_.doc(), layer, keys, axis,
                                     AlignTo::Centre);
            });
            break;
        case ArrangeAction::AlignMax:
            try_edit([&] {
                EntityArrange::align(*session_.doc(), layer, keys, axis,
                                     AlignTo::Max);
            });
            break;
        case ArrangeAction::Distribute:
            try_edit([&] {
                EntityArrange::distribute(*session_.doc(), layer, keys, axis);
            });
            break;
        case ArrangeAction::DropToFloor:
            break;
    }
}

}  // namespace skynet::editor
