#include "render/weapons/view_model.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>

#include "retroeng/core/load_hitches.h"
#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "assets/mods/replacement_mesh.h"
#include "render/weapons/view_model_models.h"
#include "render/weapons/view_model_motion.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::weapons {

float ViewModelAnimation::throw_dip() const {
    if (throw_ < 0.0f) {
        return 0.0f;
    }
    return std::sin(3.14159265358979323846f *
                    std::clamp(throw_ / throw_seconds, 0.0f, 1.0f));
}

float ViewModelAnimation::frame_seconds(float cooldown, int frames) {
    return frames <= 1
               ? 0.0f
               : std::fmin(std::fmax(cooldown, 1e-3f) /
                               static_cast<float>(frames),
                           max_frame_seconds);
}

namespace {

// Weapon table 0x43714 +0x2c, records 0-13: a gun's frames a second
// (FUN_00125deb).
constexpr std::array<float, 14> dos_fps{
    18.0f, 16.0f, 16.0f, 16.0f, 12.0f, 8.0f, 12.0f,
    13.0f, 16.0f, 16.0f, 16.0f, 16.0f, 16.0f, ViewModelAnimation::scanner_fps};

}  // namespace

float ViewModelAnimation::anim_fps(int record) {
    if (record < 0 || record >= static_cast<int>(dos_fps.size())) {
        return 1.0f / max_frame_seconds;
    }
    return dos_fps[static_cast<std::size_t>(record)];
}

int ViewModelAnimation::frame_at(float t, float fps, int frames) {
    if (frames <= 1 || fps <= 0.0f || t < 0.0f) {
        return 0;
    }
    const int k = static_cast<int>(std::floor(t * fps));
    return k < frames ? k : 0;
}

void ViewModelAnimation::fire() {
    firing_ = true;
    t_ = 0.0f;
    shot_ = 0.0f;
}

void ViewModelAnimation::throw_item() { throw_ = 0.0f; }

void ViewModelAnimation::tick(float dt, int record, int frames,
                              float cooldown) {
    if (record != record_) {
        record_ = record;
        firing_ = false;
        t_ = 0.0f;
        shot_ = -1.0f;
    }

    clock_ = std::fmod(clock_ + dt, clock_wrap);
    const float cycle = frame_seconds(cooldown, frames) *
                        static_cast<float>(std::max(frames - 1, 0));
    shot_cycle_ = cycle > 0.0f
                      ? cycle
                      : std::clamp(cooldown, min_shot_seconds,
                                   max_shot_seconds);
    if (shot_ >= 0.0f) {
        shot_ += dt;
        if (shot_ >= shot_cycle_) {
            shot_ = -1.0f;
        }
    }

    if (throw_ >= 0.0f) {
        throw_ += dt;
        if (throw_ >= throw_seconds) {
            throw_ = -1.0f;
        }
    }

    // The scanner sweeps on its own, looping its frames.
    if (record == WeaponTable::motion_detector && frames > 1) {
        t_ += dt;
        frame_ = static_cast<int>(t_ * scanner_fps) % frames;
        return;
    }

    if (!firing_) {
        frame_ = 0;
        return;
    }

    t_ += dt;
    const float fps = anim_fps(record);
    frame_ = frame_at(t_, fps, frames);
    if (t_ * fps >= static_cast<float>(frames)) {
        firing_ = false;
    }
}

void ViewModelAnimation::reset() {
    firing_ = false;
    frame_ = 0;
    t_ = 0.0f;
    shot_ = -1.0f;
    throw_ = -1.0f;
}

float ViewModelLayout::scale(int width, int height) {
    return static_cast<float>(
               std::max(height - hud::panel_pixels(width, height), 1)) /
           static_cast<float>(view_lines);
}

retroeng::render::RectF ViewModelLayout::place(
    int screen_w, int screen_h, int view_x, int frame_width, int frame_height,
    hud::HudStyle style, float dip) {
    const float s = scale(screen_w, screen_h);
    const retroeng::Vec2 centre = hud::view_centre(screen_w, screen_h, style);
    const float foot =
        static_cast<float>(screen_h) -
        static_cast<float>(hud::panel_pixels(screen_w, screen_h, style));
    const float drop = overlap + dip * throw_drop;
    const float left = std::rint(
        centre.x + static_cast<float>(view_x - screen_centre_x) * s);
    const float right = std::rint(
        centre.x + static_cast<float>(view_x - screen_centre_x + frame_width) *
                       s);
    const float bottom = std::rint(foot + drop * s);
    const float top =
        std::rint(foot + (drop - static_cast<float>(frame_height)) * s);
    return retroeng::render::RectF{left, top, right - left, bottom - top};
}

std::optional<std::string> ViewModelLayout::cfa_name(int record) {
    if (record < 0 || record > WeaponTable::motion_detector) {
        return std::nullopt;
    }
    char name[16];
    std::snprintf(name, sizeof(name), "WEAPON%02d.CFA", record);
    return std::string(name);
}

bool ViewModelLayout::hard_cut(const std::uint8_t* pixels, std::size_t size,
                               int width, int height) {
    if (width <= 0 || height <= 0 ||
        size < static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
        return false;
    }

    int opaque = 0;
    for (int y = 0; y < height; ++y) {
        if (pixels[static_cast<std::size_t>(y * width + width - 1)] != 0) {
            ++opaque;
        }
    }
    return opaque * 2 >= height;
}

std::optional<retroeng::render::RectF> ViewModelLayout::edge_fill(
    const retroeng::render::RectF& gun, int width) {
    const float screen = static_cast<float>(width);
    const float right = gun.x + gun.width;
    if (right >= screen) {
        return std::nullopt;
    }
    return retroeng::render::RectF{right, gun.y, screen - right, gun.height};
}

// ---- ViewModel (ViewModel.cs) -----------------------------------------------

ViewModel::ViewModel(retroeng::render::Renderer& renderer,
                     const formats::GameData& data, const WeaponTable& table,
                     HudArtSet set)
    : renderer_(renderer), data_(data), table_(table) {
    load(set);
}

ViewModel::~ViewModel() = default;

void ViewModel::load(HudArtSet set) {
    low_ = std::make_unique<HudArt>(renderer_, data_,
                                         HudArtSet::LowRes);
    if (set == HudArtSet::HiRes) {
        high_ = std::make_unique<HudArt>(renderer_, data_,
                                              HudArtSet::HiRes);
    } else {
        high_.reset();
    }

    // The guns' shapes for the simulation's side, read once per art set.
    for (std::size_t record = 0; record < shapes_.size(); ++record) {
        shapes_[record] = read_shape(static_cast<int>(record));
    }
}

ViewModel::GunShape ViewModel::read_shape(int record) const {
    const std::optional<std::string> name =
        ViewModelLayout::cfa_name(record);
    if (!name) {
        return GunShape{};
    }
    const HudArt& art = high_ != nullptr ? *high_ : *low_;
    const std::optional<CelShape> cel = art.cel_shape(*name);
    if (!cel || cel->frames == 0) {
        return GunShape{};
    }

    GunShape shape{cel->frames, cel->width, cel->height};
    if (!cel->from_hires) {
        return shape;
    }
    // The low twin's rectangle; half the hi-res frame when the low set lacks
    // it.
    const std::optional<CelShape> low = low_->cel_shape(*name);
    if (low && low->frames > 0) {
        shape.width = low->width;
        shape.height = low->height;
        return shape;
    }
    shape.width = cel->width / 2;
    shape.height = cel->height / 2;
    return shape;
}

ViewModel::GunShape ViewModel::shape(int record) const {
    if (record < 0 || record >= static_cast<int>(shapes_.size())) {
        return GunShape{};
    }
    return shapes_[static_cast<std::size_t>(record)];
}

HudArtSet ViewModel::art_set() const {
    return high_ != nullptr ? HudArtSet::HiRes : HudArtSet::LowRes;
}

void ViewModel::set_art_set(HudArtSet set) {
    if (set != art_set()) {
        load(set);
    }
}

void ViewModel::reload_art() { load(art_set()); }

void ViewModel::attach(WeaponSystem& weapons) {
    // The port's hook is one function where C# has an event: keep the one
    // already set (the session's shot count) and add the animation's.
    const std::function<void(int, bool)> previous = weapons.fired;
    weapons.fired = [this, previous](int record, bool thrown) {
        if (previous) {
            previous(record, thrown);
        }
        if (thrown) {
            animation_.throw_item();
        } else if (ViewModelLayout::cfa_name(record)) {
            animation_.fire();
        }
    };
}

const std::vector<HudImage>& ViewModel::frames(int record) {
    const std::optional<std::string> name =
        ViewModelLayout::cfa_name(record);
    if (!name) {
        static const std::vector<HudImage> none;
        return none;
    }
    return (high_ != nullptr ? *high_ : *low_).cel(*name);
}

int ViewModel::view_x(int record) const {
    int x = 0;
    if (record >= 0 &&
        record < static_cast<int>(table_.weapons.size())) {
        x = table_.weapons[static_cast<std::size_t>(record)].view_x;
    }
    if (x > 0) {
        return x;
    }
    if (record >= 0 &&
        record < static_cast<int>(ViewModelLayout::godot_view_x.size())) {
        return ViewModelLayout::godot_view_x[static_cast<std::size_t>(record)];
    }
    return ViewModelLayout::screen_centre_x;
}

void ViewModel::tick(float dt, const ViewModelState& state) {
    const int record = state.visible() ? state.record : -1;
    const int count = shape(record).frames;
    float cooldown = 1.0f;
    if (record >= 0 && record < static_cast<int>(table_.weapons.size())) {
        cooldown =
            table_.weapons[static_cast<std::size_t>(record)].cooldown();
    }
    animation_.tick(dt, record, count, cooldown);
}

ViewModelPose ViewModel::pose() const {
    return ViewModelPose{animation_.record(), animation_.frame(),
                         animation_.throw_dip(),
                         animation_.fire_progress(), animation_.clock()};
}

void ViewModel::draw(const ViewModelState& state, int width, int height,
                     hud::HudStyle style) {
    draw(state, width, height, style, pose());
}

void ViewModel::draw(const ViewModelState& state, int width, int height,
                     hud::HudStyle style, const ViewModelPose& pose_value) {
    if (!state.visible() || width <= 0 || height <= 0) {
        return;
    }

    const std::vector<HudImage>& cels = frames(state.record);
    if (cels.empty()) {
        return;
    }

    const int index = std::clamp(
        pose_value.record == state.record ? pose_value.frame : 0, 0,
        static_cast<int>(cels.size()) - 1);
    const HudImage& image = cels[static_cast<std::size_t>(index)];
    const std::optional<retroeng::render::RectF> where =
        place(state.record, width, height, style, pose_value.throw_dip);
    if (!where) {
        return;
    }
    const retroeng::render::RectF& rect = *where;
    const float unit =
        retroeng::render::Renderer::canvas_height / static_cast<float>(height);
    const retroeng::render::RectF target{
        rect.x * unit, rect.y * unit, rect.width * unit, rect.height * unit};
    HudArt& art = high_ != nullptr ? *high_ : *low_;
    renderer_.draw_image(
        image.handle, art.palette(), image.size(),
        retroeng::render::RectF{0.0f, 0.0f, static_cast<float>(image.width),
                                static_cast<float>(image.height)},
        target, retroeng::Vec4::one());

    // A hard cut DOS's screen edge hid: its last column out to the wider
    // screen's edge.
    if (!ViewModelLayout::hard_cut(image.pixels.data(), image.pixels.size(),
                                   image.width, image.height)) {
        return;
    }

    const std::optional<retroeng::render::RectF> fill =
        ViewModelLayout::edge_fill(rect, width);
    if (!fill) {
        return;
    }

    const retroeng::render::RectF edge{fill->x * unit, fill->y * unit,
                                       fill->width * unit, fill->height * unit};
    renderer_.draw_image(
        image.handle, art.palette(), image.size(),
        retroeng::render::RectF{static_cast<float>(image.width - 1), 0.0f, 1.0f,
                                static_cast<float>(image.height)},
        edge, retroeng::Vec4::one());
}

std::optional<retroeng::render::RectF> ViewModel::placed(
    const ViewModelState& state, const ViewModelPose& pose_value, int width,
    int height, hud::HudStyle style) {
    if (!state.visible() || width <= 0 || height <= 0) {
        return std::nullopt;
    }
    if (shape(state.record).frames == 0) {
        return std::nullopt;
    }
    return place(state.record, width, height, style, pose_value.throw_dip);
}

std::optional<retroeng::render::RectF> ViewModel::place(
    int record, int width, int height, hud::HudStyle style, float dip) const {
    const GunShape gun = shape(record);
    return ViewModelLayout::place(width, height, view_x(record), gun.width,
                                  gun.height, style, dip);
}

const ModelMesh* ViewModel::mesh_of(const weapons::ViewModelModel& model) {
    auto found = meshes_.find(&model);
    // A renderer scope's release (a map's) destroys the mesh made in it: the
    // handles are dead, so the entry is made again below (HudArt::cel's own
    // liveness check; map_released() is the explicit hook).
    if (found != meshes_.end() && found->second &&
        !renderer_.exists(found->second->mesh())) {
        meshes_.erase(found);
        found = meshes_.end();
    }
    if (found == meshes_.end()) {
        const auto started = std::chrono::steady_clock::now();
        std::optional<ModelMesh> mesh;
        if (model.model) {
            mesh = mods::ReplacementMesh::build(renderer_, palette_,
                                                *model.model,
                                                retroeng::Mat4::identity(),
                                                kept_);
        }
        found = meshes_.emplace(&model, std::move(mesh)).first;
        retroeng::devtools::LoadHitches::since("view-model mesh", started);
    }

    return found->second ? &*found->second : nullptr;
}

bool ViewModel::draw_model(const ViewModelState& state,
                           const ViewModelPose& pose_value,
                           const retroeng::render::View& view, bool enhanced,
                           int width, int height, hud::HudStyle style,
                           const FlashDraw& flash) {
    if (!state.visible() || width <= 0 || height <= 0 ||
        !view.lens.has_value()) {
        return false;
    }

    const std::shared_ptr<const weapons::ViewModelModel> model =
        weapons::ViewModelModels::drawn(state.record, enhanced);
    if (!model) {
        return false;
    }

    const ModelMesh* mesh = mesh_of(*model);
    retroeng::Mat4 to_world;
    if (mesh == nullptr || !view.lens->view.try_invert(to_world)) {
        return false;
    }

    const bool melee = state.record == WeaponTable::pipe;
    const bool current = pose_value.record == state.record;
    const ViewModelMotion::Input input{
        current ? pose_value.fire_progress : -1.0f, pose_value.throw_dip,
        pose_value.clock, melee};
    // The projection's vertical scale: the view-projection less the view.
    const retroeng::Mat4 projection = to_world * view.view_projection;
    const float m22 = projection.m[10];
    const ViewModelMotion::Frame frame = ViewModelMotion::Frame::of(
        width, height, style,
        m22 > 1e-6f ? 1.0f / m22
                    : ViewModelMotion::Frame::reference().tan_half_fov_y);
    const WeaponRecord& weapon =
        table_.weapons[static_cast<std::size_t>(state.record)];
    const retroeng::Mat4 world =
        ViewModelMotion::local(
            model->sidecar, {model->box_min, model->box_max}, input, frame,
            retroeng::Vec2{static_cast<float>(weapon.muzzle_x),
                           static_cast<float>(weapon.muzzle_y)}) *
        to_world;

    renderer_.begin_inset(
        view,
        retroeng::render::RectF{0.0f, 0.0f, renderer_.canvas_width(),
                                retroeng::render::Renderer::canvas_height},
        retroeng::render::InsetContent::Own,
        retroeng::render::InsetLayer::UnderCanvas);
    for (const ModelMesh::Part& part : mesh->parts()) {
        mesh->draw(renderer_, part, 0, world);
    }

    if (flash && current && model->sidecar.muzzle.has_value() &&
        ViewModelMotion::flashes(pose_value.frame, pose_value.fire_progress,
                                 melee)) {
        flash(world.transform_point(*model->sidecar.muzzle),
              model->sidecar.flash_size, view.position);
    }

    renderer_.end_inset();
    return true;
}

}  // namespace skynet::weapons
