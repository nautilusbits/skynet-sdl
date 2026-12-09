// The Model Viewer's window and its 3D view.

#include "editor/model_viewer.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "editor/play_key.h"
#include "editor/robot_assets.h"
#include "editor/viewer_studio.h"
#include "gameplay/enemies/enemy.h"
#include "render/level.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/replacement_mesh.h"
#include "assets/mods/robot_replacement.h"
#include "assets/mods/sprite_models.h"
#include "assets/texture_store.h"

namespace skynet::editor {

namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;

constexpr float fov = 3.14159265358979323846f / 4.0f;
constexpr float orbit_speed = 0.01f;
constexpr float zoom_step = 0.88f;
constexpr float min_zoom = 0.2f;
constexpr float max_zoom = 8.0f;
constexpr float start_yaw = 0.6f;
constexpr float start_pitch = 0.3f;
constexpr float max_pitch = 1.5f;
const retroeng::Vec4 backdrop{0.16f, 0.17f, 0.19f, 1.0f};

std::int64_t tick_ms() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               Clock::now().time_since_epoch())
        .count();
}

float tick_seconds() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration_cast<std::chrono::duration<float>>(
               Clock::now().time_since_epoch())
        .count();
}

/// A file name without its folder or extension ("BOX" for "BOX.3D").
std::string stem_of(const std::string& file) {
    std::size_t start = 0;
    const std::size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos) {
        start = slash + 1;
    }
    const std::size_t dot = file.find_last_of('.');
    if (dot == std::string::npos || dot < start) {
        return file.substr(start);
    }
    return file.substr(start, dot - start);
}

}  // namespace

void ModelViewer::window(const Vec2& at, const Vec2& size) {
    const bool shown = controls_shown_;
    controls_shown_ = false;
    std::string title;
    if (sprite_) {
        title = sprite_->first.model + " for sprite " + sprite_->first.sprite;
    } else if (subject_) {
        title = subject_->title();
    }
    if (!closed_for_ || *closed_for_ != title) {
        closed_for_.reset();
    }
    const bool appearing = !was_shown_;
    was_shown_ = shown && !title.empty() && !closed_for_;
    if (!was_shown_) {
        return;
    }

    const double now = ImGui::GetTime();
    if (subject_) {
        subject_->advance(
            last_time_ < 0.0 ? 0.0f : static_cast<float>(now - last_time_));
    }
    last_time_ = now;

    const ImGuiViewport* main = ImGui::GetMainViewport();
    // Beside the Assets panel the first time this run (a layout from before
    // may hide it), then where the user puts it.
    const ImGuiCond place = placed_ ? ImGuiCond_FirstUseEver : ImGuiCond_Always;
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x + at.x, main->Pos.y + at.y),
                            place);
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y), place);
    placed_ = true;
    if (appearing) {
        ImGui::SetNextWindowFocus();
    }

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    const std::string name = "Model Viewer: " + title + window_id;
    bool open = true;
    if (ImGui::Begin(name.c_str(), &open, flags)) {
        orbit();
        if (!sprite_ && subject_) {
            PlayKey::poll(*subject_);
        }
    }
    ImGui::End();

    // Closed: hidden until another subject is picked.
    if (!open) {
        closed_for_ = title;
    }
}

void ModelViewer::orbit() {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const Vec2 size{std::max(avail.x, 32.0f), std::max(avail.y, 32.0f)};
    view_.picture("##orbit", size);
    if (ImGui::IsItemActive() &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        yaw_ -= delta.x * orbit_speed;
        pitch_ =
            std::clamp(pitch_ + delta.y * orbit_speed, -max_pitch, max_pitch);
    }

    if (ImGui::IsItemHovered()) {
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

    ImGui::GetWindowDrawList()->AddText(
        ImVec2(at.x + 6.0f, at.y + 4.0f),
        ImGui::GetColorU32(ImGuiCol_TextDisabled),
        "drag: turn   wheel: zoom   double-click: reset");
}

void ModelViewer::render(const Level* level) {
    if (!view_.shown()) {
        return;
    }

    if (sprite_) {
        render_sprite(level, sprite_->first, sprite_->second);
        return;
    }

    if (!subject_) {
        return;
    }
    actors::EnemyRenderer* view = robot_view(level);
    if (view == nullptr) {
        return;
    }

    view->look_override = replaced_ && !show_original_
                              ? std::optional<Look>(Look::Enhanced)
                              : std::optional<Look>(Look::Original);
    subject_->robot().set_position(ViewerStudio::subject());
    const retroeng::physics::Box bounds = subject_->bounds();
    if (!begin_view(std::make_pair(bounds.min, bounds.max))) {
        return;
    }

    view->capture(subject_->robots(), frame_);
    view->draw(frame_, tick_ms());
    view_.end();
}

void ModelViewer::render_sprite(const Level* level,
                                const data::SpriteModelRow& row, float height) {
    const std::optional<SpriteRead> read = sprite_mesh(level, row);
    if (!read || !sprite_mesh_) {
        return;
    }

    // Framed for every turn and the whole bob: the placed box's corners, spun
    // about Y.
    mods::SpriteModel model;
    model.sprite = 0;
    model.row = row;
    model.static_model = read->replacement;
    model.box_min = read->box_min;
    model.box_max = read->box_max;
    const Vec3 place = ViewerStudio::subject();
    const Mat4 still = model.world(place, height, 0.0f, 0);
    const Vec3 lo = read->box_min;
    const Vec3 hi = read->box_max;

    float reach = 0.0f;
    float low = std::numeric_limits<float>::max();
    float high = std::numeric_limits<float>::lowest();
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{(i & 1) != 0 ? hi.x : lo.x,
                          (i & 2) != 0 ? hi.y : lo.y,
                          (i & 4) != 0 ? hi.z : lo.z};
        const Vec3 placed = still.transform_point(corner);
        reach = std::max(
            reach, std::sqrt((placed.x - place.x) * (placed.x - place.x) +
                             (placed.z - place.z) * (placed.z - place.z)));
        low = std::min(low, placed.y);
        high = std::max(high, placed.y);
    }

    const float bob = static_cast<float>(row.bob);
    if (!begin_view(std::make_pair(
            Vec3{place.x - reach, low - bob, place.z - reach},
            Vec3{place.x + reach, high + bob, place.z + reach}))) {
        return;
    }

    const Mat4 world = model.world(place, height, tick_seconds(), 0);
    for (const ModelMesh::Part& part : sprite_mesh_->parts()) {
        sprite_mesh_->draw(*renderer_, part, 0, world);
    }

    view_.end();
}

std::optional<ModelViewer::SpriteRead> ModelViewer::sprite_mesh(
    const Level* level, const data::SpriteModelRow& row) {
    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        mods::ModContent::files();
    if (!sprite_read_ || sprite_read_->model != row.model ||
        sprite_read_->files != files) {
        SpriteCache read;
        read.model = row.model;
        read.files = files;
        const std::string name = stem_of(row.model);
        if (files && !name.empty()) {
            read.replacement = mods::ModelReplacement::load(*files, name);
        }
        sprite_read_ = std::move(read);
        sprite_mesh_.reset();
        sprite_mesh_for_ = nullptr;
        sprite_mesh_made_ = false;
    }

    if (!sprite_read_->replacement) {
        return std::nullopt;
    }

    const std::optional<retroeng::render::TextureHandle> palette =
        palette_of(level);
    if (!palette) {
        return std::nullopt;
    }

    if (!sprite_mesh_made_ || sprite_mesh_for_ != level) {
        sprite_mesh_ = mods::ReplacementMesh::build(
            *renderer_, *palette, *sprite_read_->replacement, Mat4::identity());
        sprite_mesh_for_ = level;
        sprite_mesh_made_ = true;
    }
    if (!sprite_mesh_) {
        return std::nullopt;
    }

    // The model's box at rest, in its own space.
    Vec3 lo{0.0f, 0.0f, 0.0f};
    Vec3 hi{0.0f, 0.0f, 0.0f};
    bool any = false;
    for (const retroeng::GltfPrimitive& primitive :
         sprite_read_->replacement->model.primitives) {
        for (const Vec3& position : primitive.positions) {
            if (!any) {
                lo = position;
                hi = position;
                any = true;
            } else {
                lo = retroeng::min(lo, position);
                hi = retroeng::max(hi, position);
            }
        }
    }

    SpriteRead read;
    read.replacement = sprite_read_->replacement;
    read.box_min = lo;
    read.box_max = hi;
    return read;
}

bool ModelViewer::begin_view(const std::pair<Vec3, Vec3>& box) {
    const Vec3 centre = (box.first + box.second) * 0.5f;
    const float radius =
        std::max(1.0f, (box.second - box.first).length() * 0.5f);
    // Fitted in the narrower of the two fields of view (a tall docked panel:
    // the horizontal one).
    const float half =
        std::min(std::tan(fov * 0.5f), std::tan(fov * 0.5f) * view_.aspect());
    const float distance = radius / half * zoom_;
    // Yaw 0 looks at the robot's face: it faces -Z.
    const Vec3 eye =
        centre + distance * Vec3{std::sin(yaw_) * std::cos(pitch_),
                                 std::sin(pitch_),
                                 -std::cos(yaw_) * std::cos(pitch_)};
    const float near_plane = std::max(1.0f, distance - radius * 2.0f);
    const float far_plane = distance + radius * 2.0f;
    return view_.begin(view_.camera(eye, centre, fov, near_plane, far_plane),
                       backdrop,
                       ViewerStudio::scene(renderer_->lighting(), far_plane));
}

actors::EnemyRenderer* ModelViewer::robot_view(const Level* level) {
    if (robot_view_made_ && robot_view_for_ == level) {
        return robot_view_.get();
    }

    const std::optional<retroeng::render::TextureHandle> palette =
        palette_of(level);
    if (!palette) {
        return nullptr;
    }

    // No level for the renderer itself: its indoor shade would be the level's
    // light at the origin.
    robot_view_.reset();
    robot_textures_ = std::make_unique<TextureStore>(renderer_, *data_);
    robot_view_ = std::make_unique<actors::EnemyRenderer>(
        *renderer_, *robot_textures_, *palette, nullptr);
    robot_view_for_ = level;
    robot_view_made_ = true;
    return robot_view_.get();
}

std::optional<retroeng::render::TextureHandle> ModelViewer::palette_of(
    const Level* level) {
    if (level != nullptr) {
        return level->palette();
    }

    if (game_palette_) {
        return *game_palette_;
    }

    const std::optional<formats::Palette> palette = data_->load_palette();
    if (!palette) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> rgba(
        static_cast<std::size_t>(formats::Palette::colors) * 4);
    for (int i = 0; i < formats::Palette::colors; ++i) {
        rgba[static_cast<std::size_t>(i) * 4] = palette->r(i);
        rgba[static_cast<std::size_t>(i) * 4 + 1] = palette->g(i);
        rgba[static_cast<std::size_t>(i) * 4 + 2] = palette->b(i);
        rgba[static_cast<std::size_t>(i) * 4 + 3] = 255;
    }

    const retroeng::render::TextureHandle made =
        renderer_->create_palette(rgba.data(), rgba.size());
    game_palette_ = made;
    return made;
}

void ModelViewer::release() {
    view_.release();
}

}  // namespace skynet::editor
