#pragma once

// Port of SkyNet.Game/Level.cs: one map on the renderer, in the original palette
// look: the WLD ground (outdoor maps), the variant-1 meshes (merged into one
// world mesh per texture), the variant-3 sprites as billboards turned to the
// camera, the night sky (fill, stars and moon, or the dusk dome) and the
// HAZE.000 depth cue. World axes are the Godot port's: DOS (x, y, z) ->
// (x, -y, -z), Y up, -Z north.
//
// The mods' replacement models (Level.Replacements): a static prop whose DOS
// model a mod replaces is drawn as the glTF model in the enhanced look, from a
// second world mesh that leaves the DOS prop's triangles out; sprite models
// stand in for their billboards. Lighting, flames and atmosphere still wait for
// the Enhanced port; the renderer hooks it uses (lighting, plane grade) are
// honoured whenever the caller sets them.

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/instance.h"
#include "retroeng/render/irradiance_volume.h"
#include "retroeng/render/material.h"
#include "retroeng/render/reflection_probe.h"
#include "retroeng/render/shade.h"
#include "formats/map_file.h"
#include "formats/palette.h"
#include "formats/transfrm_prs.h"
#include "formats/wld_terrain.h"
#include "world/baking/map_block.h"
#include "world/behaviour/dynamic_colliders.h"
#include "world/dropped_sprite.h"
#include "render/enhanced/atmosphere.h"
#include "render/enhanced/fire_flames.h"
#include "render/enhanced/starry_sky.h"
#include "render/kept_set.h"
#include "assets/level_draw.h"
#include "core/look.h"
#include "core/options.h"
#include "assets/model_mesh.h"
#include "assets/mods/lod_mesh.h"
#include "assets/mods/sprite_model_view.h"
#include "assets/texture_store.h"
#include "world/water/water_level.h"
#include "world/water/water_look.h"

namespace retroeng::render {
class Renderer;
}

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::formats {
class GameData;
class Palette;
class WldTerrain;
}

namespace skynet {

class IndoorShading;
class NightMoon;
class Terrain;

namespace mods {
class KeptSurfaces;
}  // namespace mods

namespace water {
class WaterLevel;
struct WaterLook;
}  // namespace water

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Instance;
using retroeng::render::Material;
using retroeng::render::MeshHandle;
using retroeng::render::TextureHandle;

/// The night's fill behind the sky in the enhanced look: the palette's
/// (SkyNET's blue) or black (Future Shock's, ENHANCED OPTIONS' BLACK SKY).
enum class SkyFill { Dos, Black };

/// What a Level draw reads of the simulation, copied by Level::capture() so a
/// frame can be drawn on another thread while the next tick runs.
class LevelFrame {
public:
    /// The dynamic meshes' poses, in the level's order.
    std::vector<behaviour::EntityPose> poses;
    /// The sprites not drawn, by MAP file offset.
    std::unordered_set<int> hidden;
    /// The jumped billboards' moves from their records, by MAP file offset.
    std::unordered_map<int, Vec3> shifts;
    /// The water's surface now (world Y); nullopt: none drawn.
    std::optional<float> water_surface;
    bool water_pass = true;
    /// What destruction dropped on the map (the enhanced look's smoking
    /// fires).
    std::vector<DroppedSprite> drops;
    /// The way to the moon now (the shot moon falls); nullopt: the rest
    /// direction.
    std::optional<Vec3> moon_way;
    /// The animation clock (ms) the frame's records play at.
    std::int64_t clock_ms = 0;
};

/// What the simulation hands Level::capture for one frame. The pointers are
/// read only during the call (the frame keeps copies), so the simulation
/// never writes the Level a frame build on another thread reads.
struct LevelInputs {
    /// Where the dynamic meshes are now (the level behaviour); null: where the
    /// map put them.
    const behaviour::EntityPoses* poses = nullptr;
    /// The sprites not drawn, by MAP file offset (pickups taken).
    const std::unordered_set<int>* hidden_sprites = nullptr;
    /// What destruction dropped on the map (the session's): burning ones
    /// smoke in the enhanced look.
    const std::vector<DroppedSprite>* drops = nullptr;
    /// The water's surface now (world Y; the session's, moved by acts
    /// 0xD6-0xDA); nullopt: none drawn.
    std::optional<float> water_surface;
    /// False skips the water's pass (the torpedo ride).
    bool water_pass = true;
    /// The animation clock (ms); nullopt: the level's own free-running one,
    /// as DOS runs every animated record off one millisecond clock.
    std::optional<std::int64_t> clock_ms;
};

class Level final {
public:
    /// The sky's fill: palette index 0x11 on every map (black in SKYNET.COL).
    /// SKYNET.EXE sets 0x11 at every map load (FUN_0013404b / FUN_00134067 ->
    /// 0x52f00, copied to the frame clear 0x30a43), a palette index fixed in
    /// code. SKYNET.COL is the palette SKYNET.EXE loads for both games.
    static constexpr int night_sky_index = 0x11;
    /// The palette index the frame is cleared to on map `map`: 0x11 on every
    /// map, the dusk ones and indoors too (FUN_00121bdf calls FUN_00134067 at
    /// each map load, with no test of the map).
    static int clear_index(int map) {
        (void)map;
        return night_sky_index;
    }
    /// The frame's clear colour: palette index night_sky_index (black in
    /// SKYNET.COL).
    static Vec4 clear_colour(const formats::Palette& palette);


    /// The night moon (FUN_0013a132): TEXTURE.359 record 2, blitted 1:1 at the
    /// projection of the camera-rotated DOS direction (0x64000, -0x3e800,
    /// 0x32000): 29.2 degrees up.
    static constexpr int moon_bank = 359;
    static constexpr int moon_record = 2;
    static Vec3 moon_dos_direction();
    /// DOS's 320 x 200 focal length in pixels, so one moon texel spans 1/200
    /// radian across.
    static constexpr float dos_focal = 200.0f;
    /// A 320 x 200 pixel is 1.2 times as tall as wide on a 4:3 screen.
    static constexpr float dos_pixel_aspect = 1.2f;
    static constexpr float moon_distance = 1000.0f;
    /// The moon's world direction: DOS (x, y, z) -> (x, -y, -z), normalised.
    static Vec3 moon_direction();
    /// The moon quad's two triangles.
    static constexpr std::array<std::uint16_t, 6> moon_indices{0, 1, 2,
                                                               0, 2, 3};

    /// The picture FUN_0015859c shimmers, in its own lines (320 x 200).
    static constexpr int water_shimmer_lines = 200;
    /// The shimmer's steps per second.
    static constexpr int water_shimmer_steps = 24;
    /// The enhanced look's shimmer: frame pixels a water pixel reads aside.
    static constexpr int water_ripple_px = 4;

    /// The far clip and the depth-cue start per Detail, world units.
    static const std::array<float, 3>& detail_far();
    static const std::array<float, 3>& detail_cue_start();

    static constexpr int star_count = 256;
    static constexpr int star_seed = 1;
    static constexpr float star_distance = 1000.0f;

    Level(const Level&) = delete;
    Level& operator=(const Level&) = delete;
    ~Level();


    /// Loads MAP.<number> and what it stands on, from its baked block (`block`;
    /// null: baked here from the raw files).
    /// `static_robots`: false leaves the robots out of the world mesh (the
    /// enemy renderer draws them animated). `edited`: the map as an editor has
    /// it (its block baked from it); null: the data's.
    /// `kept`: the mods' surfaces kept across maps (KeptSurfaces); null: made
    /// in this map's scope.
    static std::unique_ptr<Level> load(
        retroeng::render::Renderer& renderer, const formats::GameData& data,
        int number, bool static_robots = true,
        const baking::MapBlock* block = nullptr,
        const formats::MapFile* edited = nullptr,
        mods::KeptSurfaces* kept = nullptr);

    int number() const { return number_; }
    /// This load's number, new for every Level (the next map may take this
    /// one's freed address).
    std::uint64_t load_id() const { return load_id_; }
    /// The mods' surfaces kept across maps (null: made in this map's scope).
    mods::KeptSurfaces* kept() const { return kept_; }

    /// Where this frame is seen from, for the mod models' levels of detail (the
    /// robots drawn after the level read it).
    const mods::LodView& lod_view() const { return lod_view_; }
    const formats::MapFile& map() const { return map_; }
    /// The ground mesh the map stands on; null on an indoor map.
    Terrain* ground() { return ground_ ? &*ground_ : nullptr; }
    const Terrain* ground() const { return ground_ ? &*ground_ : nullptr; }

    /// The ground terrain the map stands on; null on an indoor map.
    const formats::WldTerrain* wld() const {
        return wld_ ? &*wld_ : nullptr;
    }
    bool outdoor() const { return outdoor_; }
    /// The baked block the level was built from.
    const baking::MapBlock& block() const { return block_; }

    /// The ground left undrawn (an editor draws its edited field instead).
    bool hide_ground = false;
    /// The world mesh, the movers and the ground left undrawn (the editor's
    /// FLAT look draws them untextured instead).
    bool hide_solids = false;

    /// The level's textures (an editor sets their materials again).
    TextureStore& textures() { return *textures_; }
    const TextureStore& textures() const { return *textures_; }

    const Vec3& start() const { return start_; }
    /// Yaw (radians, about +Y, 0 looking -Z) from the start towards the facing
    /// marker.
    float start_yaw() const { return start_yaw_; }
    bool has_start() const { return has_start_; }
    TextureHandle palette() const { return palette_; }
    /// The palette with its fire colours cut out (FireFlames::mask_palette):
    /// the enhanced look's burning sprites that keep their body under their
    /// flame.
    TextureHandle fire_mask_palette() const { return fire_mask_palette_; }
    const Vec4& sky_colour() const { return sky_colour_; }
    int model_count() const { return model_count_; }
    int mesh_instances() const { return block_.mesh_instances; }
    int sprite_count() const { return block_.sprite_count; }
    /// Robots placed in their rest pose (marker type 2), segments not counted.
    int enemy_count() const { return block_.enemy_count; }
    /// Of sprite_count(), the sprites the item table lists (pickups).
    int pickup_count() const { return block_.pickup_count; }
    /// Indoors: the shade level (HAZE.000 row) of the ambient; outdoors: 63.
    int ambient_level() const { return ambient_level_; }
    int light_count() const;
    bool has_dome() const { return sky_.has_value() && sky_->mesh().index != 0; }
    /// The enhanced look's dusk sky (SunsetSky) is drawn instead of the dome.
    bool has_dusk_sky() const { return !dusk_sky_.is_none(); }
    /// The enhanced look's night sky (StarrySky) is drawn instead of the DOS
    /// stars and moon quad.
    bool has_night_sky() const { return !night_moon_.is_none(); }
    const std::vector<std::string>& missing() const { return missing_; }

    /// Whether the level is drawn in the enhanced look (apply(Look::Enhanced)
    /// with the renderer's lighting on): only then are the mods' models drawn.
    bool enhanced() const { return enhanced_; }
    /// The dusk dome's sun (the direction its brightest texels look): the
    /// enhanced look's sun on the dusk maps; null without a dome.
    const std::optional<Vec3>& dusk_sun_direction() const { return dusk_sun_; }
    /// The enhanced look's baked bounced light (IrradianceFiles), in place of
    /// its even ambient; null: none baked. One instance a map, so it uploads
    /// once.
    const std::shared_ptr<const retroeng::render::IrradianceVolume>&
    irradiance() const {
        return irradiance_;
    }
    void set_irradiance(
        std::shared_ptr<const retroeng::render::IrradianceVolume> volume) {
        irradiance_ = std::move(volume);
    }
    /// The map's reflection probes for the enhanced look (captured at load or
    /// read from the cache: ReflectionFiles); null without. One list kept, so
    /// the probes upload once.
    const std::shared_ptr<const retroeng::render::Reflections::Probes>&
    reflection_probes() const {
        return reflection_probes_;
    }
    void set_reflection_probes(
        std::shared_ptr<const retroeng::render::Reflections::Probes> probes) {
        reflection_probes_ = std::move(probes);
    }
    /// The enhanced look's depth cue colour (the haze palette entry).
    const Vec4& haze_colour() const { return haze_colour_; }
    /// Replacement models placed on this map (static and dynamic props), and
    /// the DOS triangles they hide.
    int replaced_props() const { return replaced_props_; }
    int hidden_triangles() const { return hidden_triangles_; }
    /// The world mesh without the replaced static props, its seams welded
    /// (SeamWeld); null: nothing replaced or welded (the DOS world mesh
    /// serves both looks).
    const ModelMesh* world_enhanced() const {
        return world_enhanced_ ? &*world_enhanced_ : nullptr;
    }

    /// The far clip in use: far_override, else RENDER DETAIL's.
    float far() const {
        return far_override.has_value()
                   ? *far_override
                   : detail_far()[static_cast<int>(detail)];
    }
    float cue_start() const;

    Detail detail = Detail::High;
    /// A far clip for this run, whatever RENDER DETAIL says.
    std::optional<float> far_override;

    /// The most point lights the enhanced look gathers a frame (ENHANCED
    /// OPTIONS' LIGHTS): 64 or 256, 256 by default until Menu is ported.
    int light_budget = 256;
    /// ENHANCED OPTIONS' PARTICLES: the enhanced look's dust, ash and smoke.
    ParticleLevel particles = ParticleLevel::Off;
    /// The enhanced look draws its fires as flames; off (the editor's View >
    /// Effects) they stay the DOS sprites. Set before apply().
    bool flames = true;
    /// The session's night moon (NightMoon): the quad follows it as it falls;
    /// null: the sky stands still.
    const NightMoon* moon = nullptr;

    /// The world the indoor sprite models stand on (SpriteFloor); null: on the
    /// billboard's foot. A new world forgets the feet found.
    void set_floors(retroeng::physics::CollisionWorld* world);

    /// The map's water (marker 103/104) as loaded; nullopt on a dry map.
    bool has_water() const;
    const water::WaterLevel* water() const;
    /// The water's blend colours (the surface pass and the underwater
    /// palette).
    water::WaterLook water_look() const;
    /// The inputs of the map as loaded: nothing moved or taken, its own
    /// water (a probe's capture, the editor's view).
    LevelInputs as_loaded() const;

    /// The TRANSFRM.PRS stages the level's dynamic meshes were built with.
    const formats::TransfrmPrs& transfrm() const { return transfrm_; }

    /// The shade level (HAZE.000 row) of the indoor light at `position`; the
    /// base row outdoors (what a moving model is drawn at).
    int shade_at(const Vec3& position) const;

    /// The frame's depth cue: `cued` (outdoors) the HAZE rows from `start` to
    /// `far`, nothing beyond; else, with a far clip `clip`, that clip alone at
    /// an unchanged shade; else none. `colour`: the enhanced look's haze.
    static std::optional<retroeng::render::Fog> cue_of(
        bool cued, float start, float far, std::optional<float> clip,
        const Vec4& colour = Vec4{0.0f, 0.0f, 0.0f, 0.0f});

    /// The enhanced look's water past the plane at world Y `surface`: `look`
    /// (WaterLook::surface) as its blend form, at shimmer frame `step`, on a
    /// frame `frame_lines` pixels high.
    static retroeng::render::PlaneGrade water_grade(const Vec4& look,
                                                    float surface, int step,
                                                    int frame_lines);

    /// The renderer's scene state for this level: the HAZE.000 table and,
    /// outdoors, the depth cue from the cue start to the far clip (row 63 down
    /// to row 0) with nothing beyond. The original look; the enhanced look
    /// (with the renderer's lighting on) draws the mods' replacement models;
    /// `fill` Black turns its sky and depth cue black.
    void apply(Look look = Look::Original, SkyFill fill = SkyFill::Dos);

    /// Copies what the simulation moves (`in`: poses, hidden sprites, the
    /// water, the clock) into `frame`, for a draw on another thread; the
    /// movers' and switches' drawn places `alpha` between the last two ticks
    /// (Interpolation; 1: the tick's own).
    void capture(const LevelInputs& in, LevelFrame& frame,
                 float alpha = 1.0f) const;

    /// Queues the level for one frame seen from `eye`, as `in` has it now.
    /// `pixel_angle`: the angle one pixel spans (radians): the stars' size.
    void draw(const LevelInputs& in, const Vec3& eye, float pixel_angle);

    /// Queues the level for one frame, as `frame` caught it.
    void draw(const LevelFrame& frame, const Vec3& eye, float pixel_angle);

    /// The underwater palette (SKYNTWTR.COL) over the whole canvas, HUD
    /// included; call it after the HUD while the head is under.
    void draw_underwater();

    /// The materials the level draws with, for Renderer::warm_up.
    std::vector<Material> materials() const;

    /// A world-mesh corner, quantized: closer than 1/8 world unit counts as
    /// the same when a replaced prop's triangles are found.
    struct HiddenCorner {
        SurfaceKey key;
        int x = 0;
        int y = 0;
        int z = 0;

        bool operator<(const HiddenCorner& other) const {
            return std::tie(key, x, y, z) <
                   std::tie(other.key, other.x, other.y, other.z);
        }
    };

    /// `bucket` without the triangles whose three corners all belong to a
    /// replaced prop of the same texture; its pieces shrunk to match.
    static baking::BlockBucket without(const baking::BlockBucket& bucket,
                                       const SurfaceKey& key,
                                       const std::set<HiddenCorner>& hidden);

    /// A block bucket as the batch's pieces (one per map cell), culled by their
    /// boxes.
    static std::vector<retroeng::render::MeshChunk> chunks_of(
        const baking::BlockBucket& bucket);
    /// The props' buckets with the robots' appended per key (the robots after
    /// the props, as placed).
    static std::vector<baking::BlockBucket> merge(
        const std::vector<baking::BlockBucket>& world,
        const std::vector<baking::BlockBucket>& robots);

    /// Where a sprite's model stands: on `floor_y` (the floor under its
    /// record) else its picture's foot, moved by its record's jump (`shift`,
    /// #59).
    static Vec3 model_foot(const Vec3& centre, const Vec2& size,
                           const Vec3& shift, std::optional<float> floor_y);

private:
    struct Dynamic {
        int offset = 0;
        std::vector<std::optional<ModelMesh>> stages;
        /// Its stages as static casters (drawn while it is at rest), its last
        /// pose and the frames it has kept it.
        std::vector<std::optional<ModelMesh>> at_rest;
        behaviour::EntityPose last_pose;
        int rest_frames = 0;
        /// Its stages' items in movers_set_, its replacement's per stage and
        /// level, and the run drawn last frame.
        std::vector<ItemRun> stage_items;
        std::vector<std::vector<ItemRun>> replaced_items;
        ItemRun showing;
    };

    struct SpriteGroup {
        MeshHandle quad;
        Material material;
        GpuTexture texture;
        int phase = 0;
        std::vector<baking::BlockSprite> sprites;
        std::vector<Instance> scratch;
        Material original;
        bool self_lit = false;
        int index = 0;
    };

    /// One replacement model in the DOS model's space and where the map put
    /// it.
    struct Replacement {
        mods::LodMesh mesh;
        std::vector<Mat4> placements;
        /// The level each placement draws (-1: none yet).
        std::vector<int> levels;
        /// Each placement's items in enhanced_set_, per level.
        std::vector<std::vector<ItemRun>> items;
    };

    /// A dynamic prop's replacements: where the map placed the entity and a
    /// mesh per stage (nullopt: that stage stays DOS's), with the level each
    /// stage draws (-1: none yet).
    struct DynamicReplacement {
        Mat4 placed;
        std::vector<std::optional<mods::LodMesh>> stages;
        std::vector<int> levels;
    };

    Level(retroeng::render::Renderer& renderer, const formats::GameData& data,
          int number, formats::MapFile map, baking::MapBlock block,
          bool static_robots, mods::KeptSurfaces* kept);

    void build_water();
    void build_models(bool static_robots);
    void build_replacements(bool static_robots);
    void build_sprites();
    void build_dome();
    void build_dusk_sky();
    void build_stars();
    /// The night moon as one quad round the eye, after the stars.
    void build_moon();
    /// The enhanced night's meshes: the stars (sized on the first draw), the
    /// Milky Way, the moon.
    void build_night_sky();
    /// The player start (marker 0, its Y + 0x10) facing the nearest marker 1,
    /// as DOS FUN_00121f72 places the player; else above the middle of the
    /// map's entities.
    void find_start();
    /// The kept draws (KeptSet), made on the first draw: the dome, either
    /// world, the replacement models and the movers' stages.
    void make_sets();
    /// The texture frames of `mesh`'s parts, kept from `run` on.
    void frame_parts(KeptSet& set, ItemRun run, const ModelMesh& mesh,
                     std::int64_t time);
    void draw_replacements();
    void draw_movers(const LevelFrame& frame, std::int64_t time);
    /// The replacement's run drawn for the mover `entry` at `stage`, placed
    /// by `delta`; none: the DOS stage is drawn.
    std::optional<ItemRun> replaced_stage(Dynamic& entry, int stage,
                                          const Mat4& delta);
    /// Draws a sprite group as the model a mod maps its sprite to
    /// (SpriteModels), standing on each sprite's foot, in the enhanced look;
    /// false: none (the billboards are drawn).
    bool draw_sprite_models(SpriteGroup& group, const LevelFrame& frame,
                            std::int64_t now);
    void draw_water(const LevelFrame& frame);

    /// How the enhanced look draws a sprite: as DOS does with its flames off.
    enhanced::FireSpriteLook fire_look(int sprite) const {
        return flames ? enhanced::FireFlames::sprite_look(sprite, particles)
                      : enhanced::FireSpriteLook::Dos;
    }

    /// The level's HD textures decoded on worker threads before anything asks.
    static void prefetch_hd(TextureStore& textures,
                            const baking::MapBlock& block);

    std::vector<Vertex> star_vertices(float size) const;
    /// The moon quad: as wide as its texels at DOS's focal length (the same
    /// angle to the world as in DOS, whatever the port's field of view), each
    /// texel row 1.2 times as tall.
    std::vector<Vertex> moon_vertices(const Vec3& d) const;

    /// The enhanced night: the Milky Way, the stars (resized when a pixel's
    /// angle changes) and the moon on its way now (the shot moon falls), drawn
    /// added over the black.
    void draw_night_sky(const LevelFrame& frame, float pixel_angle);
    /// The moon's disc and halo round `d`: as wide and tall as the DOS quad,
    /// facing the eye.
    std::vector<Vertex> night_moon_vertices(const Vec3& d) const;
    /// An index texture showing `rgba` (sRGB, `side` square) in the enhanced
    /// look, for the night's textured quads.
    TextureHandle night_image(const std::vector<std::uint8_t>& rgba, int side);

    retroeng::render::Renderer* renderer_ = nullptr;
    /// The mods' surfaces kept across maps (null: made in this map's scope).
    mods::KeptSurfaces* kept_ = nullptr;
    /// Where the frame is seen from, for the levels of detail.
    mods::LodView lod_view_;
    const formats::GameData* data_ = nullptr;
    int number_ = 0;
    std::uint64_t load_id_ = 0;
    formats::MapFile map_;
    std::optional<formats::WldTerrain> wld_;
    baking::MapBlock block_;
    bool outdoor_ = false;

    std::unique_ptr<TextureStore> textures_;
    std::unique_ptr<Terrain> ground_;
    std::unique_ptr<IndoorShading> shading_;
    TextureHandle palette_;
    TextureHandle fire_mask_palette_;
    TextureHandle haze_table_;
    TextureHandle water_table_;
    Vec4 sky_colour_;
    /// The palette's night fill (sky_colour_ unless BLACK SKY).
    Vec4 dos_sky_colour_;

    std::optional<ModelMesh> world_;
    std::optional<ModelMesh> sky_;
    /// The meshes that move, change stage or vanish
    /// (BehaviourModel::is_dynamic): one mesh per stage each, built where the
    /// map placed them and drawn through the poses.
    std::vector<Dynamic> dynamic_;
    std::vector<SpriteGroup> sprites_;

    /// The enhanced look's flames and air, and the fires they rise from.
    std::vector<std::pair<int, enhanced::FireFlame>> fire_sprites_;
    /// The billboards a jump act moves (Bishop's live and dead pictures, #59).
    std::vector<int> jump_sprites_;
    std::vector<enhanced::FireFlame> flames_now_;
    enhanced::FireFlames fire_flames_;
    enhanced::Atmosphere atmosphere_;
    std::optional<Vec3> dusk_sun_;
    std::shared_ptr<const retroeng::render::IrradianceVolume> irradiance_;
    std::shared_ptr<const retroeng::render::Reflections::Probes>
        reflection_probes_;
    Vec4 haze_colour_;

    /// The kept draws (make_sets).
    KeptSet sky_set_;
    KeptSet world_set_;
    KeptSet enhanced_set_;
    KeptSet movers_set_;
    ItemRun sky_items_;
    ItemRun world_items_;
    ItemRun enhanced_items_;
    bool sets_made_ = false;

    /// The enhanced look's mod content (nothing without a mod).
    bool enhanced_ = false;
    std::optional<ModelMesh> world_enhanced_;
    std::vector<Replacement> replacements_;
    std::map<int, DynamicReplacement> dynamic_replacements_;
    /// The sprites a mod draws as models (made on first draw).
    std::unique_ptr<mods::SpriteModelView> sprite_models_;
    /// The world indoor sprite models stand on (SpriteFloor) and the feet
    /// found, by MAP offset.
    retroeng::physics::CollisionWorld* floors_ = nullptr;
    std::map<int, float> sprite_feet_;
    /// The props' buckets with their seams welded (SeamWeld), kept while
    /// the level builds; empty when nothing was welded.
    std::vector<baking::BlockBucket> welded_world_;
    int replaced_props_ = 0;
    int hidden_triangles_ = 0;

    MeshHandle stars_;
    std::vector<Vec3> star_directions_;
    std::vector<std::uint32_t> star_tints_;
    std::vector<std::uint16_t> star_indices_;
    Material star_material_;
    float star_pixel_ = 0.0f;

    /// The enhanced look's dusk sky: the sphere in place of the dome.
    MeshHandle dusk_sky_;
    Material dusk_sky_material_;
    int dusk_sky_indices_ = 0;

    /// The enhanced look's night: the stars, the Milky Way and the moon.
    std::vector<enhanced::NightStar> night_stars_;
    MeshHandle night_star_mesh_;
    std::vector<std::uint16_t> night_star_indices_;
    MeshHandle night_band_;
    int night_band_indices_ = 0;
    MeshHandle night_moon_;
    std::vector<std::uint16_t> night_moon_indices_;
    Material night_added_;
    /// night_added_ over the stars' soft dot and the moon's image.
    Material night_star_material_;
    Material night_moon_material_;
    float night_pixel_ = 0.0f;
    std::vector<Vec2> moon_places_;
    std::vector<Vec2> moon_uvs_;
    Vec3 night_moon_way_;

    MeshHandle moon_;
    Material moon_material_;
    Vec2 moon_texels_;
    Vec3 moon_drawn_{};

    std::optional<water::WaterLevel> water_;
    std::optional<water::WaterLook> water_look_;

    formats::TransfrmPrs transfrm_;
    int model_count_ = 0;
    int ambient_level_ = formats::HazeTable::steps - 1;

    Vec3 start_;
    float start_yaw_ = 0.0f;
    bool has_start_ = false;

    std::vector<std::string> missing_;
    /// The frame draw(eye, pixel_angle) captures into (a draw on the
    /// simulation's thread).
    LevelFrame frame_;
    std::chrono::steady_clock::time_point clock_start_;
};

}  // namespace skynet
