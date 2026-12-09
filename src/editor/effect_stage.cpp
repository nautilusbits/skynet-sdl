#include "editor/effect_stage.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/render/renderer.h"
#include "retroeng/render/vertex.h"
#include "data/table_schemas.h"
#include "editor/viewer_studio.h"
#include "render/enhanced/effect_table.h"

namespace skynet::editor {
namespace {

// The C# constants: the camera, the effect's height (times its scale: a
// fire's flames, a blast's cloud) and the share of the area it fills, and its
// centre above its spawn point (times its scale: a fire's foot is its bottom).
constexpr float fov = 3.14159265358979323846f / 4.0f;
constexpr float orbit_speed = 0.01f;
constexpr float zoom_step = 0.88f;
constexpr float min_zoom = 0.25f;
constexpr float max_zoom = 6.0f;
constexpr float start_yaw = 0.6f;
constexpr float start_pitch = 0.15f;
constexpr float max_pitch = 1.5f;
constexpr float height = 1.8f;
constexpr float fill = 0.8f;
constexpr float centre_height = 0.7f;
// The floor under the effect (x its scale: wide enough to catch a fire's
// light).
constexpr float floor_reach = 6.0f;

const retroeng::Vec4& backdrop() {
    static const retroeng::Vec4 colour{0.16f, 0.17f, 0.19f, 1.0f};
    return colour;
}

// The floor's colour (linear).
const retroeng::Vec4& floor_colour() {
    static const retroeng::Vec4 colour{0.22f, 0.22f, 0.23f, 1.0f};
    return colour;
}

}  // namespace

EffectStage::EffectStage(retroeng::render::Renderer& renderer)
    : renderer_(&renderer),
      preview_(),
      view_(renderer),
      yaw_(start_yaw),
      pitch_(start_pitch) {}

EffectStage::~EffectStage() {
    if (renderer_ != nullptr) {
        renderer_->destroy(floor_);
    }
}

std::string EffectStage::hint() const {
    if (renderer_ == nullptr || !renderer_->lighting().has_value()) {
        return "the effects are the ENHANCED look's: switch the view's look";
    }
    if (!row_reads_) {
        return "a value the game would not read: the preview keeps the last that reads";
    }
    return "drag: turn   wheel: zoom   double-click: reset";
}

void EffectStage::show(std::string_view key,
                       const std::vector<GridColumn>& columns,
                       const Row& row) {
    const std::string name(key);
    if (!key_ || *key_ != name) {
        key_ = name;
        row_.reset();
        spawn();
    }

    std::optional<data::EffectRow> read = row_of(columns, row);
    row_reads_ = read.has_value();
    if (read) {
        row_ = std::move(read);
    }
}

void EffectStage::trigger() {
    if (key_) {
        spawn();
    }
}

void EffectStage::advance(float seconds) { preview_.advance(seconds); }

void EffectStage::picture(const retroeng::Vec2& size) {
    view_.picture("##effectView", size);
    orbit();
}

void EffectStage::spawn() {
    if (!key_) {
        return;
    }
    try {
        preview_.spawn(*key_, ViewerStudio::subject());
    } catch (const std::exception&) {
        // A row the game would not read: nothing to show (the C# call throws;
        // an editor frame keeps running).
        key_.reset();
        row_.reset();
    }
}

void EffectStage::orbit() {
    if (ImGui::IsItemActive() &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        yaw_ -= delta.x * orbit_speed;
        pitch_ =
            std::clamp(pitch_ + delta.y * orbit_speed, -max_pitch, max_pitch);
    }

    if (!ImGui::IsItemHovered()) {
        return;
    }

    const float wheel = ImGui::GetIO().MouseWheel;
    if (wheel != 0.0f) {
        zoom_ = std::clamp(zoom_ * std::pow(zoom_step, wheel), min_zoom,
                           max_zoom);
    }

    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        yaw_ = start_yaw;
        pitch_ = start_pitch;
        zoom_ = 1.0f;
    }
}

void EffectStage::render() {
    if (!view_.shown() || !key_ || !row_) {
        return;
    }

    // The distance at which the effect's height fills the area, the camera
    // orbiting its centre.
    const float size = height * preview_.scale;
    const float distance =
        size / (2.0f * std::tan(fov * 0.5f) * fill) * zoom_;
    const retroeng::Vec3 centre =
        ViewerStudio::subject() +
        retroeng::Vec3::unit_y() * (centre_height * preview_.scale);
    const retroeng::Vec3 eye =
        centre + distance * retroeng::Vec3{
                             std::sin(yaw_) * std::cos(pitch_),
                             std::sin(pitch_),
                             -std::cos(yaw_) * std::cos(pitch_)};
    const float near_plane = std::max(1.0f, distance - size * 2.0f);
    const float far_plane =
        distance +
        std::max(size * 4.0f, preview_.scale * floor_reach * 2.0f);
    const std::vector<retroeng::render::PointLight> lights =
        ViewerStudio::effect_lights(preview_.effect(), preview_.scale,
                                    preview_.age());
    const retroeng::render::TargetScene scene =
        ViewerStudio::scene(renderer_->lighting(), far_plane, lights);
    if (!view_.begin(
            view_.camera(eye, centre, fov, near_plane, far_plane), backdrop(),
            scene)) {
        return;
    }

    draw_floor(scene.lighting.has_value());
    preview_.draw(*renderer_, *row_, eye, ParticleLevel::High,
                  scene.lighting ? &*scene.lighting : nullptr);
    view_.end();
}

void EffectStage::draw_floor(bool lit) {
    if (!lit) {
        return;
    }

    if (!renderer_->exists(floor_)) {
        const std::uint32_t up = retroeng::render::Vertex::pack_normal(
            retroeng::Vec3::unit_y());
        const retroeng::render::Vertex vertices[4] = {
            {retroeng::Vec3{-1.0f, 0.0f, -1.0f}, retroeng::Vec2{0.0f, 0.0f},
             retroeng::render::Vertex::white, up},
            {retroeng::Vec3{1.0f, 0.0f, -1.0f}, retroeng::Vec2{1.0f, 0.0f},
             retroeng::render::Vertex::white, up},
            {retroeng::Vec3{1.0f, 0.0f, 1.0f}, retroeng::Vec2{1.0f, 1.0f},
             retroeng::render::Vertex::white, up},
            {retroeng::Vec3{-1.0f, 0.0f, 1.0f}, retroeng::Vec2{0.0f, 1.0f},
             retroeng::render::Vertex::white, up},
        };
        const std::uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
        floor_ = renderer_->create_mesh(vertices, 4, indices, 6);
    }

    retroeng::render::Material material = retroeng::render::Material::flat(
        floor_colour(),
        retroeng::render::RenderState{retroeng::render::queues::opaque,
                                      retroeng::render::Cull::None});
    material.shading = retroeng::render::Shading::Lit;
    const retroeng::Mat4 world =
        retroeng::Mat4::create_scale(preview_.scale * floor_reach) *
        retroeng::Mat4::create_translation(ViewerStudio::subject());
    renderer_->draw(floor_, 0, 6, material, 0, world);
}

std::optional<data::EffectRow> EffectStage::row_of(
    const std::vector<GridColumn>& columns, const Row& cells) {
    if (cells.size() < columns.size()) {
        return std::nullopt;
    }

    retroeng::JsonItem item = retroeng::JsonItem::new_object();
    for (std::size_t c = 0; c < columns.size(); ++c) {
        item.add(columns[c].key, TableGrid::json_of(cells[c]));
    }

    retroeng::JsonItem file = retroeng::JsonItem::new_object();
    std::vector<retroeng::JsonItem> items;
    items.push_back(std::move(item));
    file.add("rows", retroeng::JsonItem::new_array(std::move(items)));

    try {
        data::TableFile<std::vector<data::EffectRow>> base =
            enhanced::EffectTable::base();
        base.rows.clear();
        const data::TableFile<std::vector<data::EffectRow>> table =
            data::table_schemas::effects().apply(base, file);
        if (table.rows.size() != 1) {
            return std::nullopt;
        }
        return table.rows.front();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

}  // namespace skynet::editor
