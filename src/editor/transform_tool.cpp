#include "editor/transform_tool.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/editor/picking.h"
#include "editor/editor_camera.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/entity_arrange.h"
#include "editor/entity_clipboard.h"
#include "editor/help_tips.h"
#include "editor/prefs_file.h"
#include "editor/selection.h"
#include "editor/selection_edits.h"
#include "editor/view_picker.h"
#include "editor/viewport.h"
#include "formats/map_file.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

using formats::MapFile;
using retroeng::Vec3;
using retroeng::editor::GizmoMode;
using retroeng::editor::GizmoSpace;
using retroeng::editor::PickRay;
using retroeng::editor::TransformGizmo;

GizmoSpace space_of(const EditorPrefs& prefs) {
    return prefs.gizmo_local ? GizmoSpace::Local : GizmoSpace::World;
}

SnapSettings snapping_of(const EditorPrefs& prefs) {
    SnapSettings snap;
    snap.grid = prefs.snap_grid;
    snap.grid_size = prefs.grid_size;
    snap.angle = prefs.snap_angle;
    snap.angle_step = prefs.angle_step;
    snap.floor = prefs.snap_floor;
    return snap;
}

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

/// The label of an angle step: "64 (11.25 deg)", as the C# menu formats it.
std::string angle_step_label(int step) {
    // 0.## in the C#: two decimals at most, halves away from zero.
    const double degrees_value = static_cast<double>(step) * 360.0 /
                                 static_cast<double>(EntityDrag::angle_units);
    char number[32];
    std::snprintf(number, sizeof(number), "%.2f",
                  std::round(degrees_value * 100.0) / 100.0);
    std::string degrees(number);
    while (!degrees.empty() && degrees.back() == '0') {
        degrees.pop_back();
    }
    if (!degrees.empty() && degrees.back() == '.') {
        degrees.pop_back();
    }
    return std::to_string(step) + " (" + degrees + " deg)";
}

}  // namespace

TransformTool::TransformTool(EditorSession& session, Selection& selection,
                             SelectionEdits& edits, ViewPicker& picker,
                             EditorCamera& camera, Viewport& viewport,
                             EditorWindow& window, EditorPrefs& prefs,
                             PrefsFile& prefs_file)
    : session_(session),
      selection_(selection),
      edits_(edits),
      picker_(picker),
      camera_(camera),
      viewport_(viewport),
      window_(window),
      prefs_(prefs),
      prefs_file_(prefs_file) {}

TransformTool::~TransformTool() = default;

void TransformTool::input() {
    // A drag ended elsewhere (a document opened, a re-bake) leaves no group.
    if (!drag_) {
        group_drag_.reset();
    }

    const SDL_MouseButtonFlags buttons = SDL_GetMouseState(nullptr, nullptr);
    const bool left = (buttons & SDL_BUTTON_LMASK) != 0;
    const bool pressed = left && !left_was_down_;
    left_was_down_ = left;
    const PickRay ray = picker_.ray_at(viewport_.mouse());

    if (drag_) {
        if (left) {
            try_edit([&] {
                if (group_drag_) {
                    drag_group(ray);
                } else {
                    drag_->update(ray);
                }
            });
        } else {
            drag_->end();
            drag_.reset();
            group_drag_.reset();
            gizmo_hot_ = -1;
        }
        return;
    }

    gizmo_hot_ = -1;
    std::string instance;
    const formats::MapEntity* entity = nullptr;
    if (!viewport_.hovered() || !selection_.entity(instance, entity)) {
        return;
    }

    const GizmoMode mode =
        EntityDrag::turns(*entity) ? gizmo_mode_ : GizmoMode::Translate;
    const Vec3 origin = behaviour::BehaviourModel::position(*entity);
    const std::array<Vec3, 3> axes =
        EntityDrag::axes(mode, space_of(prefs_), *entity);
    gizmo_hot_ = TransformGizmo::hit_test(
        mode, ray, origin, axes.data(),
        TransformGizmo::size_at(camera_.eye, origin, camera_.field_of_view()));
    if (!pressed || gizmo_hot_ < 0) {
        return;
    }

    const std::optional<std::string> layer = session_.layer_of(instance);
    if (!layer) {
        return;
    }

    // Begin closes the merge; Alt+drag's duplicate then takes the copies'
    // moves (the primary's start is read before any duplicate runs).
    const int key = entity->file_offset;
    formats::MapEntity primary;
    primary.x = entity->x;
    primary.y = entity->y;
    primary.z = entity->z;
    std::optional<EntityDrag> begun = EntityDrag::begin(
        *session_.doc(), *layer, key, mode, space_of(prefs_), gizmo_hot_, ray,
        snapping_of(prefs_), [this, key](const Vec3& at) {
            const float floor = picker_.floor_at(at, key);
            if (std::isnan(floor)) {
                return std::optional<float>();
            }
            return std::optional<float>(floor);
        });
    drag_.reset();
    if (begun) {
        drag_.emplace(std::move(*begun));
    }
    group_drag_.reset();
    if (mode == GizmoMode::Translate) {
        try_edit([&] { (void)begin_group(primary); });
    }
    drag_consumed_click_ = true;
}

void TransformTool::draw() {
    if (!transform_gizmo_) {
        if (!window_.renderer()) {
            return;
        }
        transform_gizmo_ =
            std::make_unique<TransformGizmo>(*window_.renderer());
    }

    std::string instance;
    const formats::MapEntity* entity = nullptr;
    if (!selection_.entity(instance, entity)) {
        return;
    }

    const GizmoMode mode =
        drag_
            ? drag_->mode()
            : (EntityDrag::turns(*entity) ? gizmo_mode_ : GizmoMode::Translate);
    const GizmoSpace space = drag_ ? drag_->space() : space_of(prefs_);
    const Vec3 origin = behaviour::BehaviourModel::position(*entity);
    const std::array<Vec3, 3> axes = EntityDrag::axes(mode, space, *entity);
    transform_gizmo_->draw(
        mode, origin, axes.data(),
        TransformGizmo::size_at(camera_.eye, origin, camera_.field_of_view()),
        drag_ ? drag_->axis() : gizmo_hot_);
}

void TransformTool::keys() {
    ImGuiIO& io = ImGui::GetIO();
    if (!viewport_.keys() || io.KeyCtrl ||
        (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_W, false)) {
        gizmo_mode_ = GizmoMode::Translate;
    } else if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
        gizmo_mode_ = GizmoMode::Rotate;
    } else if (ImGui::IsKeyPressed(ImGuiKey_L, false)) {
        toggle_space();
    } else if (ImGui::IsKeyPressed(ImGuiKey_End, false)) {
        edits_.drop_to_floor();
    }
}

void TransformTool::toolbar() {
    ImGui::Separator();
    if (ImGui::RadioButton("Move (W)", gizmo_mode_ == GizmoMode::Translate)) {
        gizmo_mode_ = GizmoMode::Translate;
    }
    if (ImGui::RadioButton("Rotate (E)", gizmo_mode_ == GizmoMode::Rotate)) {
        gizmo_mode_ = GizmoMode::Rotate;
    }
    if (ImGui::SmallButton(prefs_.gizmo_local ? "Local (L)###space"
                                              : "World (L)###space")) {
        toggle_space();
    }
    help_tips::item(HelpPanel::Toolbar, "space");

    bool grid = prefs_.snap_grid;
    bool angle = prefs_.snap_angle;
    bool floor = prefs_.snap_floor;
    bool changed = ImGui::Checkbox("Grid", &grid);
    help_tips::item(HelpPanel::Toolbar, "Grid");
    changed |= ImGui::Checkbox("Angle", &angle);
    help_tips::item(HelpPanel::Toolbar, "Angle");
    changed |= ImGui::Checkbox("Floor", &floor);
    help_tips::item(HelpPanel::Toolbar, "Floor");
    if (changed) {
        prefs_.snap_grid = grid;
        prefs_.snap_angle = angle;
        prefs_.snap_floor = floor;
        prefs_file_.mark();
    }
}

void TransformTool::snap_menu() {
    if (!ImGui::BeginMenu("Snapping")) {
        return;
    }

    bool grid = prefs_.snap_grid;
    bool angle = prefs_.snap_angle;
    bool floor = prefs_.snap_floor;
    bool local = prefs_.gizmo_local;
    bool changed = ImGui::MenuItem("Snap to grid", "", &grid);
    const bool sizes = ImGui::BeginMenu("Grid size");
    help_tips::item(HelpPanel::Menus, "Grid size");
    if (sizes) {
        for (const int size : EditorPrefs::grid_sizes) {
            if (ImGui::MenuItem(std::to_string(size).c_str(), "",
                                prefs_.grid_size == size)) {
                prefs_.grid_size = size;
                changed = true;
            }
        }
        ImGui::EndMenu();
    }

    changed |= ImGui::MenuItem("Snap angles", "", &angle);
    const bool steps = ImGui::BeginMenu("Angle step");
    help_tips::item(HelpPanel::Menus, "Angle step");
    if (steps) {
        for (const int step : EditorPrefs::angle_steps) {
            if (ImGui::MenuItem(angle_step_label(step).c_str(), "",
                                prefs_.angle_step == step)) {
                prefs_.angle_step = step;
                changed = true;
            }
        }
        ImGui::EndMenu();
    }

    changed |= ImGui::MenuItem("Snap to floor while moving", "", &floor);
    changed |= ImGui::MenuItem("Local axes", "L", &local);
    if (ImGui::MenuItem("Drop selection to floor", "End")) {
        edits_.drop_to_floor();
    }

    if (changed) {
        prefs_.snap_grid = grid;
        prefs_.snap_angle = angle;
        prefs_.snap_floor = floor;
        prefs_.gizmo_local = local;
        prefs_file_.mark();
    }
    ImGui::EndMenu();
}

void TransformTool::toggle_space() {
    prefs_.gizmo_local = !prefs_.gizmo_local;
    prefs_file_.mark();
}

std::optional<TransformTool::GroupDrag> TransformTool::begin_group(
    const formats::MapEntity& entity) {
    std::string layer;
    const std::vector<int> keys = selection_.keys(layer);
    if (keys.empty() || (!ImGui::GetIO().KeyAlt && keys.size() < 2)) {
        return std::nullopt;
    }

    std::vector<int> moved = keys;
    if (ImGui::GetIO().KeyAlt) {
        moved =
            EntityClipboard::duplicate(*session_.doc(), layer, keys,
                                       Position{0, 0, 0}, DuplicateStep::Drag);
        selection_.select_keys(moved);
        retroeng::Log::info("Edit",
                            "Alt+drag: duplicated as " + keys_text(moved));
    }

    const MapFile& map = session_.doc()->map(layer);
    GroupDrag drag;
    drag.layer = layer;
    for (const int key : moved) {
        if (const formats::MapEntity* found = map.try_get_entity_at(key)) {
            drag.starts[key] =
                Vec3{static_cast<float>(found->x), static_cast<float>(found->y),
                     static_cast<float>(found->z)};
        }
    }
    drag.from = Vec3{static_cast<float>(entity.x), static_cast<float>(entity.y),
                     static_cast<float>(entity.z)};

    group_drag_ = drag;
    return drag;
}

void TransformTool::drag_group(const retroeng::editor::PickRay& ray) {
    if (!group_drag_ || !drag_ || session_.doc() == nullptr) {
        return;
    }

    const GroupDrag& group = *group_drag_;
    const std::map<std::string, int> fields = drag_->fields_for(ray);
    const float dx = static_cast<float>(fields.at("x")) - group.from.x;
    const float dy = static_cast<float>(fields.at("y")) - group.from.y;
    const float dz = static_cast<float>(fields.at("z")) - group.from.z;

    std::map<int, Position> to;
    for (const auto& [key, start] : group.starts) {
        to[key] = Position{
            static_cast<int>(std::lround(start.x + dx)),
            static_cast<int>(std::lround(start.y + dy)),
            static_cast<int>(std::lround(start.z + dz)),
        };
    }
    EntityArrange::move(*session_.doc(), group.layer, to);
}

void TransformTool::make() {
    transform_gizmo_ = std::make_unique<TransformGizmo>(*window_.renderer());
}

void TransformTool::forget() {
    drag_.reset();
    group_drag_.reset();
    drag_consumed_click_ = false;
}

bool TransformTool::takes_click() {
    if (!drag_consumed_click_ && !drag_) {
        return false;
    }
    drag_consumed_click_ = drag_.has_value();
    return true;
}

}  // namespace skynet::editor
