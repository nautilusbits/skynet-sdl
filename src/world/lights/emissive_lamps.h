#pragma once

// Port of SkyNet.Game/Enhanced/EmissiveLamps.cs: lamps where the DOS art is
// lit, and its fires' lamps: the Godot port's ENHANCED _place_emissive_lights
// (main.gd, removed in git 3dfe3b6) and the light of its fire_effect.gd. A DOS
// interior has hardly any light entities; the light is painted into the textures (strips, panels, screens), so every
// triangle of an emissive record is sampled against the record's lit texels on
// a barycentric grid, the lit points are gathered into `cell`-sized cells per
// mesh, in its own frame, and each cell gets a lamp `drop` in front of its
// patch — the brightest `max_lamps` cells. A patch that doesn't face down (a
// wall panel, a screen) hangs its lamp under the top of its mesh instead,
// dimmer. Pure CPU, no GPU objects.
//
// Where this follows the Godot code over its comments: the range is
// clamp(extent * 1.2 + 600, 750, 3200) (`range_scale` 9 was declared and never
// used); the colour is the fixed `colour()`, not the texels' mean.
//
// The classifier's part (mask_of, for_map) is EmissionClassifier's; the lit
// mask of a record the caller already knows is emissive comes in directly.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::formats {
class GameData;
class Model3D;
class MapFile;
class Palette;
class TextureBank;
struct MapEntity;
struct TextureRecord;
}  // namespace skynet::formats

namespace skynet::lights {

struct HandLight;
struct MapLight;

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;

/// A point light the enhanced look derives from the DOS art.
struct LampLight {
    /// World position (the port's axes: Y up).
    Vec3 position;
    /// Linear 0-1 tint.
    Vec3 colour;
    /// Where the falloff's window reaches 0, world units.
    float range = 0.0f;
    /// The energy the falloff takes (the Godot light_energy, i.e.
    /// energy_at_ref of the intensity at 150 u). A flickering lamp's base
    /// energy, scaled per frame by EmissiveLamps::flicker_scale.
    float energy = 0.0f;
    /// A fire: its energy follows flicker_scale.
    bool flicker = false;
    /// The flicker's phase, radians (0 for a steady lamp).
    float phase = 0.0f;
    /// A lit wall patch whose lamp went up under its mesh's top (diagnostics).
    bool lifted = false;
    /// The way its lit patch faces in the world (unit; zero: none known, a
    /// fire).
    Vec3 facing;
    /// How much its lit triangles agree on `facing`: |sum w_k n_k| / sum w_k,
    /// 1 for one flat patch, near 0 for a bulb lit all round (LampSpots reads
    /// it).
    float coherence = 0.0f;
    /// The placed mesh's model name (no ".3D"; empty: a fire).
    std::string model;
    /// The lit patch's main texture word (bank << 7 | record; -1: none).
    int texture = -1;
    /// The placed record's MAP file offset (-1: none).
    int entity = -1;
};

/// The lit texels of an emissive record, row-major `width()` x `height()`.
/// `scan_size()` is the long side of the mask image the Godot port sampled
/// (its sample density rule reads it).
class LitMask {
public:
    LitMask(int width, int height, std::vector<bool> lit, int scan_size);

    int width() const { return width_; }
    int height() const { return height_; }
    int scan_size() const { return scan_size_; }
    const std::vector<bool>& lit() const { return lit_; }

    /// Whether the texel under `uv` is lit (1 = the record's size, wrapped).
    bool at(const Vec2& uv) const;

private:
    int width_ = 0;
    int height_ = 0;
    int scan_size_ = 0;
    std::vector<bool> lit_;
};

/// One emissive record's triangles of a mesh, in the mesh's own frame:
/// positions, texel coordinates (1 = the record's size) and the visible-side
/// normal per vertex; indices in triples.
struct EmissiveSurface {
    LitMask mask;
    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::vector<Vec3> normals;
    std::vector<int> indices;
    /// The texture word these triangles draw with (-1: not known).
    int texture = -1;
};

/// A placed mesh's emissive surfaces, its placement and its local bounds (for
/// the top a wall panel's lamp is hung under).
struct EmissiveMesh {
    Mat4 world;
    Vec3 bounds_min;
    Vec3 bounds_max;
    std::vector<EmissiveSurface> surfaces;
    /// The model's name (no ".3D") and the placed record's MAP file offset,
    /// for overrides.
    std::string model;
    int entity = -1;
};

/// A fire sprite: its sprite index, the foot of its billboard (world), its
/// world height and a seed for the flicker's phase (the MAP file offset, as
/// the Godot port seeded it).
struct FireSprite {
    int sprite_index = 0;
    Vec3 base;
    float world_height = 0.0f;
    int seed = 0;
};

class EmissiveLamps {
public:
    /// The mask a texture word's record gives, or null: null when the word has
    /// no emissive record (cache it).
    using MaskSource = std::function<const LitMask*(int)>;
    /// A bank's records, or null (cache it).
    using BankSource = std::function<const formats::TextureBank*(int)>;

    /// The lamp budget per level (main.gd EMIT_LIGHT_MAX was 128 and left FS
    /// MAP.129 dark). The frame lights the nearest of them (LightGather, at
    /// most 256), so it bounds the bake and the per-frame sort only.
    static constexpr int max_lamps = 512;
    /// main.gd EMIT_LIGHT_SHADOWS: how many of the first lamps cast shadows in
    /// Godot.
    static constexpr int shadow_lamps = 4;
    /// main.gd EMIT_CELL: the cell the lit points are gathered in, world
    /// units.
    static constexpr float cell = 900.0f;
    /// Lamps of patches this close (one world cell, one facing) are one light,
    /// their energy summed: overlapping copies of a fitting, lit as before at
    /// one cap slot.
    static constexpr float merge_cell = 200.0f;
    /// main.gd EMIT_DROP: how far in front of its patch a lamp hangs.
    static constexpr float drop = 60.0f;
    /// main.gd EMIT_LIGHT_ENERGY: the intensity at 150 u (a bright corridor
    /// bleached at 0.14).
    static constexpr float intensity_at_ref = 0.10f;
    /// main.gd EMIT_RANGE_SCALE: declared there, never used (see the header
    /// notes).
    static constexpr float range_scale = 9.0f;
    /// The range rule main.gd used: extent * 1.2 + 600, clamped 750-3200.
    static constexpr float range_extent_scale = 1.2f;
    static constexpr float range_base = 600.0f;
    static constexpr float range_min = 750.0f;
    static constexpr float range_max = 3200.0f;
    /// main.gd EMIT_CEILING_NY: a patch whose world normal's Y is at or under
    /// -this is a ceiling.
    static constexpr float ceiling_ny = 0.5f;
    /// main.gd EMIT_CEILING_GAP: a wall patch's lamp hangs at least this far
    /// under its mesh's top.
    static constexpr float ceiling_gap = 30.0f;
    /// A patch whose world normal's Y is at or over this is a floor panel or a
    /// desk top.
    static constexpr float floor_ny = 0.5f;
    /// How far over a floor panel its lamp hangs (it lights the room, not the
    /// panel).
    static constexpr float floor_rise = 150.0f;
    /// main.gd EMIT_WALL_SCALE: a wall patch's lamp energy factor.
    static constexpr float wall_scale = 0.6f;
    /// main.gd _lit_samples: samples per triangle side =
    /// clamp(texels across / 5, 2, 14).
    static constexpr int samples_min = 2;
    static constexpr int samples_max = 14;
    static constexpr float texels_per_sample = 5.0f;
    /// The Godot mask image: the ENHANCED texture (4x upscale), at most 96 px
    /// on the long side.
    static constexpr int godot_upscale = 4;

    /// fire_effect.gd: intensity at 150 u = clamp(h / 450, 0.18, 0.32).
    static constexpr float fire_height_div = 450.0f;
    static constexpr float fire_intensity_min = 0.18f;
    static constexpr float fire_intensity_max = 0.32f;
    /// fire_effect.gd: range = clamp(h * 9, 500, 2400).
    static constexpr float fire_range_scale = 9.0f;
    static constexpr float fire_range_min = 500.0f;
    static constexpr float fire_range_max = 2400.0f;
    /// fire_effect.gd: the light sits at flame base + h * 0.35.
    static constexpr float fire_light_height = 0.35f;

    /// main.gd EMIT_LIGHT_COLOR.
    static const Vec3& colour();
    /// fire_effect.gd: the fire's light colour.
    static const Vec3& fire_colour();

    /// fire_effect.gd _process: the energy factor at `seconds`.
    static float flicker_scale(float seconds, float phase);

    /// flicker_scale's mean over time (its sines average out).
    static constexpr float mean_flicker = 0.82f;

    /// A record's lit mask, or nullopt when EmissionClassifier does not call it
    /// a lamp. The record's first frame, as the classifier reads it.
    /// `max_fraction` replaces emission_max() when given: the classifier reads
    /// the record 1:1, where Godot read a 4x upscale bilinear-shrunk to 96 px,
    /// and MAP.214's corridor strips (448/4, 448/5) come out at 22.9 % lit
    /// here, just over the cut.
    static std::optional<LitMask> mask_of(
        const formats::TextureRecord& record, const formats::Palette& palette,
        const std::vector<bool>& lit_table,
        std::optional<float> max_fraction = std::nullopt);

    /// A model's emissive surfaces (frame 0) placed by `world`; nullopt when
    /// none of its records emits. `mask` gives a texture word's mask.
    static std::optional<EmissiveMesh> from_model(
        const formats::Model3D& model, const Mat4& world,
        const MaskSource& mask);

    /// A map's lamps from the data: every variant-1 mesh placed as Level places
    /// it (robots left out, as Godot's pass read only the map's meshes), then
    /// the fires. Returns the art lamps (capped) followed by the fire lamps.
    /// `max_fraction`: see mask_of().
    static std::vector<LampLight> for_map(
        const formats::GameData& data, const formats::MapFile& map, int number,
        std::optional<float> max_fraction = std::nullopt);

    /// The lamps of a level's emissive meshes: the brightest max_lamps cells
    /// (weight = lit area), ties kept in mesh and cell order. Deterministic.
    static std::vector<LampLight> build(
        const std::vector<EmissiveMesh>& meshes);

    /// The fire lamps (fire_effect.gd's light): the sprite's world height
    /// shaped by its kind, intensity clamp(h / 450, 0.18, 0.32) at 150 u,
    /// range clamp(h * 9, 500, 2400), at flame base + h * 0.35 over the foot,
    /// flickering.
    static std::vector<LampLight> fires(const std::vector<FireSprite>& fires);

    /// The lit bulbs' steady omni lamps (bank 204's lit pendants), keyed for
    /// the overrides by the sprite as a texture word.
    static std::vector<LampLight> bulbs(const std::vector<FireSprite>& sprites);

    /// The map lights with the ones under a lit pendant (bulbs) moved to its
    /// bulb: the map puts its light 60-100 u under the bulb at twice the bulb
    /// lamp's energy, so the glow lit the walls a rod's length under the drawn
    /// bulb. A lamp post's light (heads) stays.
    static std::vector<MapLight> at_bulbs(const std::vector<MapLight>& map,
                                          const std::vector<LampLight>& lamps);

    /// The hand lights of `map` as steady omni lamps (no facing, no model).
    static std::vector<LampLight> hand(const std::vector<HandLight>& rows,
                                       int map);

    /// A fire's flicker phase from its seed (Godot hashed it; any fixed spread
    /// will do).
    static float phase_of(int seed);

    /// A mesh's highest point in the world (its local box's corners).
    static float top_y(const EmissiveMesh& mesh);

    /// main.gd _lit_samples: the lit points of a triangle on a barycentric
    /// grid of clamp(texels across / 5, 2, 14) steps a side, wrapped; fills
    /// `hits` with their (s, t) and returns the samples taken.
    static int lit_samples(const LitMask& mask, const Vec2& u0, const Vec2& u1,
                           const Vec2& u2, std::vector<Vec2>& hits);

    /// A variant-1 mesh's placement as Level builds it: DOS FUN_0014e100's
    /// rotation in the port's axes, at (x, -y, -z).
    static Mat4 placement_of(const formats::MapEntity& entity);

    /// The map's fire sprites (or those `wanted` names) placed as Level places
    /// its billboards: centred on the record (outdoors never under the
    /// ground), the height of the record's largest frame at
    /// SpriteRules::sprite_scale.
    static std::vector<FireSprite> fire_sprites(
        const formats::GameData& data, const formats::MapFile& map, int number,
        const BankSource& bank, const std::function<bool(int)>& wanted);

    /// A sprite's world height: its record's tallest frame at
    /// SpriteRules::sprite_scale.
    static std::optional<float> sprite_height(const formats::GameData& data,
                                              int bank_no, int record,
                                              const BankSource& bank);
};

}  // namespace skynet::lights
