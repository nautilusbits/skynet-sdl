#pragma once

// Port of SkyNet.Game/Weapons/ViewModelAnimation.cs: the held gun's frame
// clock with no GPU, and where the gun goes on the screen. Frame 0 is the
// idle pose; a shot plays frames 0..n-1 once at the weapon's own rate
// (anim_fps, DOS's) and returns to 0, and the next shot starts it over, as DOS
// does. The motion detector sweeps on its own. A throw lowers the gun for
// throw_seconds.

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "retroeng/render/view.h"
#include "assets/hud_art.h"
#include "gameplay/hud/hud_layout.h"
#include "gameplay/hud/hud_state.h"
#include "core/look.h"
#include "assets/model_mesh.h"
#include "core/hud_art_set.h"
#include "gameplay/weapons/scanner.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::weapons {
struct ViewModelModel;
}  // namespace skynet::weapons

namespace skynet::mods {
class KeptSurfaces;
}  // namespace skynet::mods

namespace skynet {
class HudArt;
}  // namespace skynet

namespace skynet::weapons {

class WeaponSystem;
class WeaponTable;

/// What the view-model needs from the game for one frame.
struct ViewModelState {
    /// The held gun's DOS record (WEAPONnn.CFA); -1 none.
    int record = -1;
    /// False in the jeep or the HK: their guns have no view-model.
    bool on_foot = true;
    /// The view follows a rocket.
    bool rocket_eye = false;
    /// Anything else that takes the gun away: death, a scripted view, the
    /// torpedo ride.
    bool hidden = false;

    bool visible() const {
        return record >= 0 && on_foot && !rocket_eye && !hidden;
    }
};

class ViewModelAnimation {
public:
    static constexpr float max_frame_seconds = 1.0f / 8.0f;
    static constexpr float throw_seconds = 0.3f;
    /// The motion detector's sweep runs while it is in hand, record 13's
    /// +0x2c frames a second (SKYNET.EXE v1.01 FUN_0011ff00), no shot needed.
    static constexpr float scanner_fps = Scanner::sweep_fps;
    /// clock() starts over after an hour (float precision).
    static constexpr float clock_wrap = 3600.0f;
    /// The shortest and longest shot a 3D gun kicks for when its art has no
    /// fire frames (one frame: the machine gun, the laser cannon): the shot
    /// lasts its cooldown, held in here.
    static constexpr float min_shot_seconds = 0.06f;
    static constexpr float max_shot_seconds = 0.2f;

    int record() const { return record_; }
    int frame() const { return frame_; }
    bool firing() const { return firing_; }

    /// Seconds of animation run (paused when the game is), for a 3D gun's sway.
    float clock() const { return clock_; }

    /// How far the shot's animation has run, 0..1 (frames 1..n-1); -1 when
    /// none plays (a 3D gun's kick).
    float fire_progress() const {
        return shot_ >= 0.0f && shot_cycle_ > 0.0f
                   ? std::clamp(shot_ / shot_cycle_, 0.0f, 1.0f)
                   : -1.0f;
    }

    /// How far the throw has lowered the gun: 0 rest, 1 lowest.
    float throw_dip() const;

    /// Seconds a fire frame lasts for a gun of `frames` frames.
    static float frame_seconds(float cooldown, int frames);

    /// The fire animation's frames a second for `record` (SKYNET.EXE v1.01).
    static float anim_fps(int record);

    /// The frame shown `t` seconds after a shot at `fps`: 0, 1, ... n-1, then
    /// 0 (the animation over). DOS starts at the rest frame and a new shot
    /// starts over, so held fire may never reach the last frames (the laser
    /// rifle: 0, 1, 2).
    static int frame_at(float t, float fps, int frames);

    /// The held gun fired (or the pipe swung): the animation starts over.
    void fire();

    /// A thrown item left the hand.
    void throw_item();

    /// Advances `dt` seconds for the held `record`, whose CFA has `frames`
    /// frames and whose shots are `cooldown` seconds apart.
    void tick(float dt, int record, int frames, float cooldown);

    /// Back to the idle pose (a load, a respawn).
    void reset();

private:
    float t_ = 0.0f;
    float throw_ = -1.0f;
    /// Seconds since the last shot (-1 none) and how long a shot moves a 3D
    /// gun.
    float shot_ = -1.0f;
    float shot_cycle_ = 0.0f;
    float clock_ = 0.0f;
    int record_ = -1;
    int frame_ = 0;
    bool firing_ = false;
};

/// Where the gun goes on the screen. DOS draws a 320 x 160 view above its
/// 40-line panel, the gun's frame with its left edge at the record's view X
/// (+0x00) and its foot on the panel, aimed at the view's centre (160, 80).
/// Here one DOS pixel of the view is (view height) / 160 screen pixels on
/// both axes (the view's height is what the panel leaves, as
/// hud::panel_pixels says), and DOS x 160 is the crosshair's column
/// (hud::view_centre), so the art points where it did; the frame sinks
/// `overlap` DOS pixels behind the panel (fly_camera.gd HUD_OVERLAP). A hi-res
/// (640 x 480) frame is drawn into the rectangle of its 320 x 200 twin: the
/// hi-res art has square pixels where the low set's are tall, so neither half
/// nor any header offset places it (fly_camera.gd _layout_viewmodel).
class ViewModelLayout {
public:
    static constexpr int view_lines = 160;
    static constexpr int screen_centre_x = 160;
    static constexpr float overlap = 14.0f;
    /// How far a throw lowers the gun, in DOS pixels.
    static constexpr float throw_drop = 24.0f;

    /// Screen pixels per DOS pixel of the gun.
    static float scale(int width, int height);

    /// The gun's rectangle in screen pixels, edges on whole pixels, for a
    /// frame of `frame_width` x `frame_height` DOS pixels (the 320 x 200
    /// art's size) at `view_x`.
    static retroeng::render::RectF place(
        int screen_w, int screen_h, int view_x, int frame_width,
        int frame_height, hud::HudStyle style = hud::HudStyle::Classic,
        float dip = 0.0f);

    /// The Godot port's view X per on-foot record 0..13 (fly_camera.gd
    /// _weapons vx), for a record whose table row has none (the shipped
    /// table's agree with it).
    static constexpr std::array<int, 14> godot_view_x{
        62, 156, 154, 154, 64, 156, 175, 168, 160, 152, 160, 128, 156, 168};

    /// The CFA of an on-foot record (0..13); nullopt for the thrown items and
    /// the vehicle guns.
    static std::optional<std::string> cfa_name(int record);

    /// Whether a frame ends on the right in a hard cut (issue #44): at least
    /// half its last column opaque, as WEAPON06 and WEAPON11, whose art DOS's
    /// 320-pixel screen clipped.
    static bool hard_cut(const std::uint8_t* pixels, std::size_t size,
                         int width, int height);

    /// Where a hard-cut gun's last column is stretched to (its right edge to
    /// the screen's, its own rectangle kept: the aim stays); nullopt when the
    /// art reaches the edge.
    static std::optional<retroeng::render::RectF> edge_fill(
        const retroeng::render::RectF& gun, int width);
};

/// The view-model animation's record, frame, throw dip, shot progress and clock
/// for one frame (ViewModel::pose()).
struct ViewModelPose {
    int record = -1;
    int frame = 0;
    float throw_dip = 0.0f;
    /// The shot's animation, 0..1; -1 none.
    float fire_progress = -1.0f;
    /// Seconds of animation run, for a 3D gun's sway.
    float clock = 0.0f;

    bool operator==(const ViewModelPose& other) const {
        return record == other.record && frame == other.frame &&
               throw_dip == other.throw_dip &&
               fire_progress == other.fire_progress && clock == other.clock;
    }
    bool operator!=(const ViewModelPose& other) const {
        return !(*this == other);
    }
};

/// Port of SkyNet.Game/Weapons/ViewModel.cs: the gun in the soldier's hands
/// (fly_camera.gd viewmodel): WEAPONnn.CFA of the held record on the canvas,
/// its foot on the panel and its art aimed at the crosshair
/// (ViewModelLayout), animated by ViewModelAnimation. The low set's frames come
/// from MDMDIMGS.BSA; the hi-res set's from MDMDHRES.BSA (a CFA it lacks falls
/// back to the low one), drawn into the low frame's rectangle. Drawn in the
/// canvas pass before the HUD, so the panel covers its foot.
class ViewModel {
public:
    ViewModel(retroeng::render::Renderer& renderer,
              const formats::GameData& data, const WeaponTable& table,
              HudArtSet set = HudArtSet::LowRes);
    ~ViewModel();

    ViewModel(const ViewModel&) = delete;
    ViewModel& operator=(const ViewModel&) = delete;

    ViewModelAnimation& animation() noexcept { return animation_; }
    const ViewModelAnimation& animation() const noexcept { return animation_; }

    /// The art set (as DosHud::art_set()); changing it reloads the frames.
    HudArtSet art_set() const;
    void set_art_set(HudArtSet set);

    /// Makes the frames again (a renderer scope released them).
    void reload_art();

    /// The map's renderer scope was released: the 3D guns' meshes made in it
    /// are made again on their next draw (AppHost's EnterLevel, as the
    /// WeaponRenderer's drops). Their surfaces' colour textures outlive the map
    /// when a KeptSurfaces holds them (set_kept()).
    void map_released() { meshes_.clear(); }

    /// The palette the DOS art and the 3D guns' surfaces are drawn through (the
    /// game's, as WeaponRenderer's); a 3D gun needs it to make its materials.
    void set_palette(retroeng::render::TextureHandle palette) {
        palette_ = palette;
        meshes_.clear();
    }

    /// The surfaces kept across maps (mods::KeptSurfaces): a 3D gun's materials
    /// then reuse their colour textures instead of uploading them again on
    /// every map.
    void set_kept(mods::KeptSurfaces* kept) {
        kept_ = kept;
        meshes_.clear();
    }

    /// Hooks the weapon system's shots: a gun's shot or the pipe's swing plays
    /// the fire animation, a throw lowers the gun. A hook already set (the
    /// session's shot count) is kept and called first.
    void attach(WeaponSystem& weapons);

    /// Frames of a record in the current set (empty: no view-model).
    const std::vector<HudImage>& frames(int record);

    /// The view X of a record: the table's, or the Godot port's when the table
    /// has none.
    int view_x(int record) const;

    /// Advances the animation by `dt` seconds (a frame or a tick).
    void tick(float dt, const ViewModelState& state);

    /// Queues the gun on the canvas of a `width` x `height` screen.
    void draw(const ViewModelState& state, int width, int height,
              hud::HudStyle style = hud::HudStyle::Classic);
    /// Queues the gun at `pose`.
    void draw(const ViewModelState& state, int width, int height,
              hud::HudStyle style, const ViewModelPose& pose);

    /// The animation's state now, for a draw on another thread.
    ViewModelPose pose() const;

    /// A 3D gun's muzzle flash: its world point, size and the eye (the weapon
    /// renderer's DrawFlash).
    using FlashDraw =
        std::function<void(const retroeng::Vec3&, float, const retroeng::Vec3&)>;

    /// Queues the held gun's 3D model (mods::ViewModelModels::drawn()) at
    /// `pose` through `view` (the frame's camera, with its lens: the frame's
    /// point lights light it) on a `width` x `height` frame with `style`'s
    /// panel, as an inset under the canvas with its own depth; on a shot's
    /// first frame `flash` draws the muzzle flash (world point, size, eye) in
    /// the inset too. False when there is none to draw (the DOS art is drawn
    /// then).
    bool draw_model(const ViewModelState& state, const ViewModelPose& pose,
                    const retroeng::render::View& view, bool enhanced,
                    int width, int height, hud::HudStyle style,
                    const FlashDraw& flash = {});

    /// Where the gun at `pose` is drawn (screen pixels; one DOS pixel of its
    /// low frame is ViewModelLayout::scale()), nullopt when none is: what is
    /// drawn over its art (the motion detector's plot) is placed from it.
    std::optional<retroeng::render::RectF> placed(
        const ViewModelState& state, const ViewModelPose& pose, int width,
        int height, hud::HudStyle style = hud::HudStyle::Classic);

private:
    /// A gun's frame count and the DOS size its rectangle is placed from (the
    /// low twin's for a hi-res frame).
    struct GunShape {
        int frames = 0;
        int width = 0;
        int height = 0;
    };

    void load(HudArtSet set);
    GunShape read_shape(int record) const;
    GunShape shape(int record) const;
    std::optional<retroeng::render::RectF> place(int record, int width,
                                                 int height,
                                                 hud::HudStyle style,
                                                 float dip) const;

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    const WeaponTable& table_;
    std::unique_ptr<HudArt> low_;
    std::unique_ptr<HudArt> high_;
    /// Simulation side: tick(), pose(), placed(). They read only the
    /// animation and the guns' shapes (made in load(), while no frame is
    /// built), never the art the build thread draws and caches from.
    ViewModelAnimation animation_;
    std::array<GunShape, ViewModelLayout::godot_view_x.size()> shapes_{};
    /// The 3D guns' meshes, made on first use (again after a renderer scope
    /// released them, or a remount's new models).
    std::map<const weapons::ViewModelModel*, std::optional<ModelMesh>> meshes_;
    retroeng::render::TextureHandle palette_;
    /// The surfaces kept across maps (null: made in the map's scope).
    mods::KeptSurfaces* kept_ = nullptr;

    /// The model's mesh, built on first use.
    const ModelMesh* mesh_of(const weapons::ViewModelModel& model);
};

}  // namespace skynet::weapons
