#pragma once

// Port of SkyNet.Game/Weapons/WeaponRenderer.cs: what WeaponSystem has in the
// world, drawn: the effect sprites (impacts, explosions, the muzzle flare) and
// the lobbed bodies as camera-facing sprites, and the bolts and rockets with
// their .3D model (MDMDENMS.BSA) along their flight. Textures and models are
// made on first use.
//
// The Campaign's drops (the sprites destroyed records leave) are drawn too,
// standing on their foot: items and scenery at 1:1, a multi-frame record
// animated as the map's own sprites are. In the enhanced look a mod's sprite
// model stands where the billboard would, and a burning drop's painted flames
// give way to FireFlames.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/material.h"
#include "world/dropped_sprite.h"
#include "core/look.h"
#include "formats/bytes.h"
#include "render/enhanced/fire_flames.h"
#include "render/enhanced/impact_effects.h"
#include "core/options.h"
#include "assets/model_mesh.h"
#include "assets/mods/sprite_model_view.h"
#include "assets/texture_store.h"
#include "gameplay/weapons/impact_pieces.h"
#include "gameplay/weapons/impact_poses.h"
#include "gameplay/weapons/projectile.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::weapons {

class WeaponSystem;
class WeaponTable;

/// An effect sprite as caught for a frame (Effect).
struct EffectPose {
    EffectKind kind = EffectKind::Flash;
    int bank = 0;
    int record = 0;
    float size = 0.0f;
    int frame = 0;
    retroeng::Vec3 position;
    float dos_scale = 0.0f;
};

/// A projectile as caught for a frame (Projectile); the ammo record is copied,
/// as the C# record struct is.
struct ProjectilePose {
    bool lobbed = false;
    AmmoRecord ammo;
    retroeng::Vec3 position;
    retroeng::Vec3 velocity;
    /// A planted satchel: `position` is its foot on the floor.
    bool planted = false;
};

/// What WeaponRenderer draws of a WeaponSystem, copied by
/// WeaponRenderer::capture: drawn on another thread while the next tick runs
/// (the engine-threads plan B1).
class WeaponFrame {
public:
    std::vector<EffectPose> effects;
    std::vector<ProjectilePose> projectiles;
    std::vector<ImpactPieces::Piece> pieces;
    std::vector<PuffPose> puffs;
    std::vector<BlastPose> blasts;

    /// The pieces caught, read with Piece::active set.
    const ImpactPieces::Piece* slots() const { return pieces.data(); }
    int piece_count() const { return static_cast<int>(pieces.size()); }
};

class WeaponRenderer {
public:
    /// World units per texel of a thrown item's sprite (the item banks at 1:1).
    static constexpr float sprite_scale = 1.0f;
    /// A bolt's model glows by its own light (enhanced::GameLights' bolt
    /// light): lit, no shadow (shadowless()).
    static constexpr retroeng::render::Shading bolt_shading =
        retroeng::render::Shading::Lit;

    /// A bolt's part kept out of the sun's shadow map: Lit draws cast shadows
    /// (issue #4).
    static ModelMesh::Part shadowless(ModelMesh::Part part);

    /// `kept`: the mods' surfaces kept across maps; null: made in the map's
    /// scope.
    WeaponRenderer(retroeng::render::Renderer& renderer,
                   const formats::GameData& data,
                   retroeng::render::TextureHandle palette,
                   mods::KeptSurfaces* kept = nullptr);

    WeaponRenderer(const WeaponRenderer&) = delete;
    WeaponRenderer& operator=(const WeaponRenderer&) = delete;

    /// Frames of an effect bank's record 0 (for WeaponSystem::effect_frames).
    int frames_of(int bank);

    /// The frame a lobbed body's sprite shows at `animation_ms` (issue #73):
    /// DOS's draw callback 0x123914 queues it with frame -1, which
    /// FUN_00149e00 turns into the free-running clock / ms % frames, as a map
    /// sprite's; in flight and after bounces alike.
    int lobbed_frame(const AmmoRecord& ammo, std::int64_t animation_ms);

    /// The turn (radians) of a thrown item's model at `animation_ms`: one turn
    /// a cycle of its sprite's frames (TEXTURE.217: 9 x 71 ms, about 1.6 a
    /// second). An item sprite (the satchel, dropped, not thrown) does not
    /// tumble.
    float tumble_angle(const AmmoRecord& ammo, std::int64_t animation_ms);

    /// Where a lobbed body `height` tall is drawn from: its position in
    /// flight; planted, `height` / 2 over its foot, as DOS stands the
    /// satchel's map sprite (FUN_00124619).
    static retroeng::Vec3 thrown_centre(const ProjectilePose& p, float height);

    /// World units per texel of an effect's sprite whose largest side is
    /// `tex_max`: DOS's own scale in the ORIGINAL look, the port's size
    /// otherwise (issue #44).
    static float effect_scale(const EffectPose& e, int tex_max, Look look);

    /// A bolt's model's scale (x across, y along its flight): DOS's 1:1, or an
    /// enhanced laser's thin, long streak (issue #63).
    static retroeng::Vec2 bolt_scale(const std::string& model, Look look);
    /// A bolt's part's material as drawn: an enhanced laser shines by itself,
    /// bright into the glow; the rest as built.
    static retroeng::render::Material bolt_material(
        const retroeng::render::Material& material, const std::string& model,
        Look look);

    /// The palette the enhanced look adds a muzzle flash through: each colour
    /// scaled by its brightest channel, black at glow_dark or under, whole at
    /// glow_full. The flare's dark brown rim (TEXTURE.219 indices 116-118,
    /// brightest 94-151) adds nothing; its flame (index 14 up) stays whole.
    /// DOS draws the rim opaque (no blend tables): the original look keeps it.
    static std::vector<std::uint8_t> glow_palette(formats::ByteSpan rgba);
    static constexpr int glow_dark = 160;
    static constexpr int glow_full = 216;

    /// Loads what a weapon table can show, so the first shot does not stall;
    /// returns the materials for Renderer::warm_up.
    std::vector<retroeng::render::Material> preload(const WeaponTable& table);

    /// The look: with the enhanced `lighting` the effects (impacts,
    /// explosions, the muzzle flare) are unlit and the other sprites take the
    /// sun and the baked light (LookLighting::sprite_material); null: the
    /// original look.
    void apply(const std::optional<retroeng::render::Lighting>& lighting);

    /// ENHANCED OPTIONS' PARTICLES (the app's ApplyLook): the sparks off the
    /// impact pieces, and the dust and fireballs of the enhanced look.
    ParticleLevel particles = ParticleLevel::Off;
    /// The level's palette with its fire colours cut out (Level::
    /// fire_mask_palette()): a burning drop's body under its flame in the
    /// enhanced look; none: drawn whole.
    retroeng::render::TextureHandle fire_mask;

    /// Queues every effect, lobbed body and bolt for a frame seen from `eye`.
    void draw(WeaponSystem& weapons, const retroeng::Vec3& eye);

    /// Copies what draw(WeaponFrame, ...) reads of `weapons` into `frame`, for
    /// a draw on another thread. `alpha`: how far the frame is between the last
    /// two ticks (Interpolation; 1: the tick's own places).
    static void capture(const WeaponSystem& weapons, WeaponFrame& frame,
                        float alpha = 1.0f);

    /// Whether an effect of `kind` draws its sprite in `look`. DOS flashes
    /// (record 0x6d80) are a walker's (0x13c600) and a deathmatch avatar's
    /// (0x130710); it has none for the player's own shots, so not in a vehicle
    /// either, and the enhanced look lights them without a sprite.
    static bool draws_sprite(EffectKind kind, Look look);

    /// Queues the effects, lobbed bodies and bolts as `weapons` caught them.
    void draw(const WeaponFrame& weapons, const retroeng::Vec3& eye);
    /// The same, the thrown items animated at `animation_ms`.
    void draw(const WeaponFrame& weapons, const retroeng::Vec3& eye,
              std::int64_t animation_ms);

    /// Queues the DOS muzzle flare (WeaponSystem::flash_bank) `size` units
    /// across at `at`, facing `eye`: a 3D gun's own flash, drawn in its inset
    /// over the gun (no depth test: a gun held along the view hides its own
    /// muzzle).
    void draw_flash(const retroeng::Vec3& at, float size,
                    const retroeng::Vec3& eye);

    /// Queues the sprites destroyed records left (GameSession::drops()),
    /// standing on their foot: items and scenery at 1:1, a multi-frame record
    /// animated as the map's own sprites are.
    void draw_drops(const std::vector<DroppedSprite>& drops,
                    const retroeng::Vec3& eye, std::int64_t now_ms);

    /// The map's scope was released: the drops' models, sprites and bolts made
    /// in it are made again. A sprite first made on a map (a robot's death
    /// blast, bank 358) kept past its scope draws a stale handle the renderer
    /// drops: no explosion after a load or a map change (issues #10, #13).
    void map_released();

private:
    struct Sprite {
        GpuTexture texture;
        retroeng::render::Material material;
    };
    struct Model {
        ModelMesh mesh;
        /// Which end is the nose: the side of the body's centre
        /// (projectile.gd _body_forward).
        bool forward = false;
    };

    /// A sprite's texture and material, made on first use; null when the record
    /// does not exist (kept, so a miss is not looked for again).
    const Sprite* sprite(int bank, int record);
    /// The model in MDMDENMS.BSA, then MDMDOBJS.BSA; null when neither has it.
    const Model* model(const std::string& file);
    const Sprite* lobbed_sprite(const AmmoRecord& ammo);
    /// A mod's model for a thrown item's sprite in the enhanced look, the
    /// size of the sprite, tumbling (tumble_angle). False: no model, or an
    /// item sprite (the satchel: its pickup's model would bob and turn as a
    /// pickup does): the billboard draws.
    bool draw_thrown_model(const ProjectilePose& p, float height,
                           std::int64_t animation_ms);
    /// The level-of-detail key every thrown model shares (map offsets and
    /// drop ids are >= 0).
    static constexpr int thrown_seed = -1;
    /// The enhanced look's laser bolt (across, along its flight) times its
    /// model: a streak, not a shard (issue #63).
    static constexpr float laser_across = 0.5f;
    static constexpr float laser_along = 2.0f;
    /// The enhanced look's laser core: its texels this many times (sRGB), past
    /// the glow's threshold.
    static constexpr float laser_core = 2.0f;
    static bool enhanced_laser(const std::string& model, Look look);

    /// The look the effects are drawn in now (apply).
    Look look_now() const { return sprite_tint_ ? Look::Enhanced : Look::Original; }
    /// Drawn by the ENHANCED look's particles in place of the sprite (dust,
    /// fireballs).
    static bool generated(EffectKind kind) {
        return kind == EffectKind::Impact || kind == EffectKind::Explosion;
    }

    /// A billboard with a material as drawn now (the look's tint, or unlit for
    /// an effect).
    void draw_billboard(const Material& material, const retroeng::Vec3& eye,
                        const retroeng::Vec3& at, float width, float height,
                        int frame);

    /// A sprite's material as drawn now: an effect's unlit, the rest lit by
    /// the tint (the original look's when there is none).
    Material look(const Sprite& s, bool effect) const;

    void draw_blasts(const std::vector<BlastPose>& blasts);
    void draw_puffs(const std::vector<PuffPose>& puffs);
    void draw_sparks(const WeaponFrame& frame);

    retroeng::render::Renderer* renderer_ = nullptr;
    const formats::GameData* data_ = nullptr;
    /// Made again at every map: what is first made on a map dies with its
    /// scope (map_released).
    std::unique_ptr<TextureStore> textures_;
    retroeng::render::TextureHandle palette_;
    /// glow_palette() of the game palette; none without one.
    retroeng::render::TextureHandle glow_palette_;
    /// The drops a mod draws as models.
    mods::SpriteModelView sprite_models_;
    enhanced::FireFlames fire_flames_;
    /// The flames of the drops drawn this frame (scratch, cleared per call).
    std::vector<enhanced::FireFlame> drop_flames_;
    retroeng::render::MeshHandle quad_;
    std::map<std::pair<int, int>, std::optional<Sprite>> sprites_;
    /// Keyed by the file name in lower case (the C# dictionary ignores case).
    std::map<std::string, std::optional<Model>> models_;
    /// The frame draw(WeaponSystem, ...) captures into.
    WeaponFrame frame_;

    /// The enhanced look's sprite tint (no original look: null) and the light
    /// all around (linear; the dust takes it).
    std::optional<retroeng::Vec4> sprite_tint_;
    retroeng::Vec3 ambient_;
    enhanced::ImpactEffects effects_;
};

}  // namespace skynet::weapons
