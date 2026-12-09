#include "editor/place_drag.h"

#include <cstddef>
#include <cstdio>
#include <exception>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "retroeng/core/log.h"
#include "retroeng/editor/selection_outline.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/entity_picking.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/view_picker.h"
#include "editor/viewport.h"
#include "formats/map_file.h"
#include "formats/model3d.h"

namespace skynet::editor {

namespace {

using formats::MapFile;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;

/// The ghost of a placed entity.
constexpr Vec4 ghost_colour{0.3f, 1.0f, 0.45f, 1.0f};
constexpr const char* drag_payload = "SKYNET_PLACE";

std::string trimmed(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

PlaceDrag::PlaceDrag(EditorSession& session, ShownLevel& shown,
                     Selection& selection, ViewPicker& picker,
                     Viewport& viewport, EditorWindow& window)
    : session_(session),
      shown_(shown),
      selection_(selection),
      picker_(picker),
      viewport_(viewport),
      window_(window) {}

PlaceDrag::~PlaceDrag() = default;

void PlaceDrag::source(
    const std::function<std::optional<PlaceItem>()>& source) {
    if (drag_cancelled_ || !shown_.layer() || !ImGui::BeginDragDropSource()) {
        return;
    }

    const std::optional<PlaceItem> item = source();
    ImGui::SetDragDropPayload(drag_payload, nullptr, 0, ImGuiCond_None);
    const std::string label =
        item ? "Place " + trimmed(item->label) : "Nothing to place";
    ImGui::TextUnformatted(label.c_str());
    ImGui::TextDisabled(ghost_at_ ? "Release to place, Esc cancels"
                                  : "Over the view to place");
    ImGui::EndDragDropSource();
    drag_item_ = item;
}

void PlaceDrag::frame() {
    const bool down =
        drag_pixel_.has_value() || ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!down) {
        drag_cancelled_ = false;
    }

    if (!drag_item_) {
        ghost_at_.reset();
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        cancel();
        return;
    }

    // Over the view the ghost sits where the ray meets the ground or an
    // entity; over a panel there is none.
    Vec2 pointer;
    bool over_view = false;
    // Over the view: the Viewport window's picture under the pointer (its
    // coordinates).
    if (drag_pixel_) {
        pointer = *drag_pixel_;
        over_view = true;
    } else {
        pointer = viewport_.mouse();
        over_view = viewport_.hovered();
    }
    ghost_at_ =
        over_view ? picker_.ground_under(pointer) : std::optional<Vec3>();
    if (down) {
        return;
    }

    drop_item(*drag_item_);
}

void PlaceDrag::draw() {
    if (!drag_item_ || !ghost_at_ || !ghost_outline_) {
        return;
    }
    const std::optional<std::string> layer = shown_.layer();
    if (!layer || session_.doc() == nullptr) {
        return;
    }

    const PlaceItem& item = *drag_item_;
    const Vec3 at = *ghost_at_;

    // The ghost model of a prop: its triangles about its origin, kept for the
    // next frames.
    const auto model_of = [this](const PlaceItem& place,
                                 const MapFile& map) -> const GhostModel* {
        std::string name;
        if (place.name) {
            name = *place.name;
        } else {
            const auto found = place.fields.find("nameIndex");
            if (found != place.fields.end() && found->second >= 0 &&
                static_cast<std::size_t>(found->second) < map.names().size()) {
                name = map.names()[static_cast<std::size_t>(found->second)];
            }
        }
        if (name.empty() || session_.data() == nullptr) {
            return nullptr;
        }
        if (ghost_model_ && ghost_model_->name == name) {
            return &*ghost_model_;
        }

        const std::optional<formats::Model3D> model =
            session_.data()->load_model(name + ".3D");
        if (!model) {
            return nullptr;
        }

        // Each face fanned into triangles, up to the outline's cap.
        std::vector<Vec3> triangles;
        const std::vector<formats::ModelVertex>& verts = model->vertices();
        const std::size_t cap =
            static_cast<std::size_t>(
                retroeng::editor::SelectionOutline::max_triangles) *
            3;
        for (const formats::ModelFace& face : model->faces()) {
            for (std::size_t k = 2;
                 k < face.indices.size() && triangles.size() < cap; ++k) {
                const int a = face.indices[0];
                const int b = face.indices[k - 1];
                const int c = face.indices[k];
                if (a < 0 || b < 0 || c < 0 ||
                    static_cast<std::size_t>(a) >= verts.size() ||
                    static_cast<std::size_t>(b) >= verts.size() ||
                    static_cast<std::size_t>(c) >= verts.size()) {
                    continue;
                }
                for (const int index : {a, b, c}) {
                    const formats::Vec3f point = formats::Model3D::to_y_up(
                        verts[static_cast<std::size_t>(index)]);
                    triangles.push_back(Vec3{point.x, point.y, point.z});
                }
            }
        }
        if (triangles.empty()) {
            return nullptr;
        }

        GhostModel made;
        made.name = name;
        made.triangles = std::move(triangles);
        made.min = made.triangles.front();
        made.max = made.triangles.front();
        for (const Vec3& point : made.triangles) {
            made.min = retroeng::min(made.min, point);
            made.max = retroeng::max(made.max, point);
        }
        ghost_model_ = std::move(made);
        return &*ghost_model_;
    };

    if (item.kind == PlaceKind::Prop) {
        if (const GhostModel* model =
                model_of(item, session_.doc()->map(*layer))) {
            ghost_placed_.clear();
            for (const Vec3& triangle : model->triangles) {
                ghost_placed_.push_back(triangle + at);
            }
            ghost_outline_->draw(model->min + at, model->max + at,
                                 ghost_placed_.data(), ghost_placed_.size());
            return;
        }
    }

    Vec3 centre;
    Vec3 half;
    if (item.kind == PlaceKind::Robot) {
        half = EntityPicking::robot_half;
        centre = at + Vec3{0.0f, half.y, 0.0f};
    } else {
        half = EntityPicking::point_half;
        centre = at + Vec3{0.0f, static_cast<float>(item.lift()), 0.0f};
    }
    ghost_outline_->draw(centre - half, centre + half);
}

void PlaceDrag::drop_item(const PlaceItem& item) {
    const std::optional<std::string> layer = shown_.layer();
    if (ghost_at_ && layer && session_.doc() != nullptr) {
        std::optional<int> key;
        try {
            key =
                PlacePalette::place(*session_.doc(), *layer, item, *ghost_at_);
        } catch (const std::exception& e) {
            retroeng::Log::warn("Edit", e.what());
        }
        if (key) {
            selection_.select(OutlinerItem{*shown_.instance(), *key});
            char line[512];
            std::snprintf(line, sizeof(line),
                          "Placed %s as %s @%d at %.0f,%.0f,%.0f",
                          trimmed(item.label).c_str(), layer->c_str(), *key,
                          ghost_at_->x, ghost_at_->y, ghost_at_->z);
            retroeng::Log::info("Edit", line);
        }
    }

    drag_item_.reset();
    ghost_at_.reset();
    drag_pixel_.reset();
}

void PlaceDrag::cancel() {
    drag_item_.reset();
    ghost_at_.reset();
    drag_pixel_.reset();
    drag_cancelled_ = true;
    ImGui::ClearDragDrop();
}

void PlaceDrag::make() {
    ghost_outline_ = std::make_unique<retroeng::editor::SelectionOutline>(
        *window_.renderer());
    ghost_outline_->colour = ghost_colour;
}

}  // namespace skynet::editor
