#include "render/level.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/render/culling.h"
#include "retroeng/render/material.h"
#include "retroeng/render/rectangle.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/shade.h"
#include "retroeng/render/srgb.h"
#include "retroeng/render/vertex.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/wld_terrain.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "render/enhanced/atmosphere.h"
#include "world/lights/emissive_lamps.h"
#include "render/enhanced/fire_flames.h"
#include "render/enhanced/look_lighting.h"
#include "render/enhanced/seam_weld.h"
#include "render/enhanced/sky_data.h"
#include "render/enhanced/starry_sky.h"
#include "render/enhanced/sunset_sky.h"
#include "world/lights/indoor_shading.h"
#include "assets/mods/materials.h"
#include "assets/mods/mod_content.h"
#include "world/night_moon.h"
#include "assets/mods/model_replacement.h"
#include "assets/mods/replacement_mesh.h"
#include "world/collision/sprite_floor.h"
#include "assets/mods/sprite_models.h"
#include "world/sprite_rules.h"
#include "assets/static_batch.h"
#include "world/terrain.h"
#include "assets/texture_store.h"
#include "world/water/water_level.h"
#include "world/water/water_look.h"
#include "assets/fire_sprites.h"
#include "world/dusk_maps.h"

namespace skynet {

using retroeng::Plane;
using retroeng::render::Bounds;
using retroeng::render::Cull;
using retroeng::render::Depth;
using retroeng::render::Fog;
using retroeng::render::FogBeyond;
using retroeng::render::MeshChunk;
using retroeng::render::PlaneGrade;
using retroeng::render::PlaneRemap;
using retroeng::render::RenderState;
using retroeng::render::Shading;
using retroeng::render::Vertex;
using skynet::formats::BsaArchive;
using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using skynet::formats::HazeTable;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::formats::Palette;
using skynet::formats::WldTerrain;
using skynet::baking::BlockBucket;
using skynet::baking::BlockDynamic;
using skynet::baking::BlockSprite;
using skynet::baking::BlockSpriteGroup;
using skynet::baking::MapBlock;
using skynet::baking::MapBaker;
using skynet::behaviour::BehaviourModel;
using skynet::behaviour::EntityPose;
using skynet::mods::ModContent;
using skynet::mods::ModelReplacement;
using skynet::mods::ReplacementMesh;
using skynet::mods::SpriteModel;
using skynet::mods::SpriteModels;
using skynet::mods::SpriteModelView;
using skynet::water::WaterLevel;
using skynet::water::WaterLook;

namespace {

constexpr float tau = 6.28318530717958647692f;

/// The loads so far (Level::load_id): the light cache tells a new map from
/// the freed one at its address by it.
std::atomic<std::uint64_t> loads{0};

std::string map_name(int number) {
    char text[16];
    std::snprintf(text, sizeof(text), "MAP.%03d", number);
    return text;
}

/// A block bucket as the batch's: (key, texture, vertices, indices, pieces),
/// its texture made or found. `piece_storage` must not reallocate while the
/// batch is built.
StaticBatch::BuildBucket block_bucket(TextureStore& textures,
                                      const BlockBucket& bucket,
                                      std::vector<MeshChunk>& pieces) {
    StaticBatch::BuildBucket out;
    if (bucket.key.texture) {
        const skynet::TextureRef& ref = *bucket.key.texture;
        if (std::optional<GpuTexture> texture =
                textures.get(ref.bank, ref.record, ref.opaque)) {
            out.key = SurfaceKey{texture->handle, bucket.key.flat};
            out.texture = texture;
        } else {
            out.key = SurfaceKey{TextureHandle{}, HazeTable::haze_index};
        }
    } else {
        out.key = SurfaceKey{TextureHandle{}, bucket.key.flat};
    }

    out.vertices = &bucket.vertices;
    out.indices = &bucket.indices;
    pieces = Level::chunks_of(bucket);
    if (!pieces.empty()) {
        out.pieces = &pieces;
    }
    return out;
}

/// A block bucket's surface key as the batch sees it (the C# Bucket()).
SurfaceKey bucket_surface_key(TextureStore& textures,
                              const BlockBucket& bucket) {
    if (bucket.key.texture) {
        const skynet::TextureRef& ref = *bucket.key.texture;
        if (std::optional<GpuTexture> texture =
                textures.get(ref.bank, ref.record, ref.opaque)) {
            return SurfaceKey{texture->handle, bucket.key.flat};
        }
        return SurfaceKey{TextureHandle{}, HazeTable::haze_index};
    }
    return SurfaceKey{TextureHandle{}, bucket.key.flat};
}

/// The DOS props' models as the bake reads them: MDMDOBJS.BSA first, then
/// MDMDENMS.BSA; archives open once.
class PropModels {
public:
    explicit PropModels(const GameData& data) : data_(data) {}

    std::optional<std::vector<std::uint8_t>> read(const std::string& file) {
        std::optional<std::vector<std::uint8_t>> bytes = read(objects_, file);
        if (!bytes) {
            bytes = read(enemies_, file);
        }
        if (!bytes || bytes->empty()) {
            return std::nullopt;
        }
        return bytes;
    }

private:
    std::optional<std::vector<std::uint8_t>> read(const std::string& archive,
                                                  const std::string& file) {
        BsaArchive* opened = open(archive);
        if (opened == nullptr) {
            return std::nullopt;
        }
        return opened->read(file);
    }

    BsaArchive* open(const std::string& name) {
        const auto found = archives_.find(name);
        if (found != archives_.end()) {
            return found->second.get();
        }
        std::unique_ptr<BsaArchive> archive;
        if (data_.exists(name)) {
            try {
                archive = data_.open_archive(name);
            } catch (const std::exception&) {
                archive = nullptr;
            }
        }
        BsaArchive* raw = archive.get();
        archives_[name] = std::move(archive);
        return raw;
    }

    const GameData& data_;
    const std::string objects_ = "MDMDOBJS.BSA";
    const std::string enemies_ = "MDMDENMS.BSA";
    std::map<std::string, std::unique_ptr<BsaArchive>> archives_;
};

/// A map/model name's key, case-insensitive (C# StringComparer.OrdinalIgnoreCase).
struct NameLess {
    bool operator()(const std::string& a, const std::string& b) const {
        return retroeng::vfs_path::lower_ascii(a) <
               retroeng::vfs_path::lower_ascii(b);
    }
};

/// Corners closer than 1/this world unit count as the same when a replaced
/// prop's triangles are found (C# Level.MatchScale).
constexpr float match_scale = 8.0f;

std::optional<ModelMesh> build_buckets(
    retroeng::render::Renderer& renderer, TextureStore& textures,
    TextureHandle palette, const std::vector<BlockBucket>& buckets,
    bool vertex_shade, std::optional<LevelDraw> draw = std::nullopt) {
    std::vector<StaticBatch::BuildBucket> build;
    build.reserve(buckets.size());
    // One piece list per bucket, reserving so the pointers stay put.
    std::vector<std::vector<MeshChunk>> pieces(buckets.size());
    for (std::size_t i = 0; i < buckets.size(); ++i) {
        build.push_back(block_bucket(textures, buckets[i], pieces[i]));
    }
    return StaticBatch::build(renderer, palette, RenderState::solid(), build,
                              vertex_shade, Shading::Lit, draw);
}

/// A mover's stage as static casters (caster_of, Motion::AtRest): the same
/// mesh.
std::optional<ModelMesh> at_rest(const std::optional<ModelMesh>& stage) {
    if (!stage) {
        return std::nullopt;
    }

    std::vector<ModelMesh::Part> parts = stage->parts();
    for (ModelMesh::Part& part : parts) {
        part.material.caster =
            caster_of(LevelDraw::Mover, part.texture ? part.texture->frames : 1,
                      Motion::AtRest);
    }
    return ModelMesh{stage->mesh(), std::move(parts), stage->triangles()};
}

/// A sprite's billboard: scale(size.x, size.y, 1) * rotation_y(angle) *
/// translation(centre) written out, the products' zero terms dropped (the
/// same floats, no two matrix products per sprite).
Mat4 billboard(const Vec2& size, float angle, const Vec3& centre) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    Mat4 out = Mat4::zero();
    out.m[0] = size.x * c;
    out.m[2] = size.x * -s;
    out.m[5] = size.y;
    out.m[8] = s;
    out.m[10] = c;
    out.m[12] = centre.x;
    out.m[13] = centre.y;
    out.m[14] = centre.z;
    out.m[15] = 1.0f;
    return out;
}

/// Whether two poses draw the same (a mover keeping its pose).
bool same_pose(const EntityPose& a, const EntityPose& b) {
    return a.delta == b.delta && a.stage == b.stage &&
           a.visible == b.visible && a.solid == b.solid;
}

}  // namespace

// ---- The queries ------------------------------------------------------------

Vec4 Level::clear_colour(const Palette& palette) {
    return Vec4{palette.r(night_sky_index) / 255.0f,
                palette.g(night_sky_index) / 255.0f,
                palette.b(night_sky_index) / 255.0f, 1.0f};
}

Vec3 Level::moon_dos_direction() {
    return Vec3{409600.0f, -256000.0f, 204800.0f};
}

Vec3 Level::moon_direction() {
    const Vec3 d = moon_dos_direction();
    return Vec3{d.x, -d.y, -d.z}.normalized();
}

const std::array<float, 3>& Level::detail_far() {
    static const std::array<float, 3> far{1176.0f, 1944.0f, 3992.0f};
    return far;
}

const std::array<float, 3>& Level::detail_cue_start() {
    static const std::array<float, 3> start{720.0f, 1744.0f, 1744.0f};
    return start;
}

int Level::light_count() const {
    return shading_ != nullptr ? shading_->light_count() : 0;
}

bool Level::has_water() const { return water_.has_value(); }

const WaterLevel* Level::water() const {
    return water_ ? &*water_ : nullptr;
}

WaterLook Level::water_look() const {
    return water_look_ ? *water_look_ : WaterLook{};
}

int Level::shade_at(const Vec3& position) const {
    if (outdoor_ || shading_ == nullptr) {
        return HazeTable::steps - 1;
    }
    return shading_->vertex_shade(position, Vec3{0.0f, 0.0f, 0.0f});
}

float Level::cue_start() const {
    return std::min(detail_cue_start()[static_cast<int>(detail)], far());
}

std::optional<Fog> Level::cue_of(bool cued, float start, float far_clip,
                                 std::optional<float> clip,
                                 const Vec4& colour) {
    const int lit = HazeTable::steps - 1;
    if (cued) {
        Fog fog{start, far_clip, static_cast<float>(lit), 0.0f};
        fog.beyond = FogBeyond::Clip;
        fog.colour = colour;
        return fog;
    }

    // Indoors: every row the same, only the clip (start just short of the
    // end: a range, not a step).
    if (clip) {
        Fog fog{*clip - 1.0f, *clip, static_cast<float>(lit),
                static_cast<float>(lit)};
        fog.beyond = FogBeyond::Clip;
        fog.colour = colour;
        return fog;
    }
    return std::nullopt;
}

void Level::set_floors(retroeng::physics::CollisionWorld* world) {
    floors_ = world;
    sprite_feet_.clear();
}

void Level::apply(Look look, SkyFill fill) {
    enhanced_ = look == Look::Enhanced && renderer_->lighting().has_value();
    renderer_->set_shade_table(haze_table_);

    // BLACK SKY (#83): the clear and the haze black, the stars and moon
    // still drawn over them; ORIGINAL keeps the palette's.
    const bool black = enhanced_ && fill == SkyFill::Black;
    const Vec4 black_fill{0.0f, 0.0f, 0.0f, 1.0f};
    sky_colour_ = black ? black_fill : dos_sky_colour_;
    const Vec4 haze = black ? black_fill : haze_colour_;

    std::optional<Fog> cue = cue_of(
        outdoor_ && !haze_table_.is_none(), cue_start(), far(),
        outdoor_ ? std::nullopt : far_override,
        enhanced_ ? haze : Vec4{0.0f, 0.0f, 0.0f, 0.0f});
    // ENHANCED's own curve (dusk: haze only far); ORIGINAL stays linear.
    if (cue && enhanced_) {
        cue->exponent = enhanced::LookLighting::cue_exponent(
            enhanced::LookLighting::preset_of(number_, outdoor_));
    }
    renderer_->set_fog(cue);

    // The sprites take the enhanced light: the masked fires keep their body
    // under their flame, the self-lit ones stay at full light and the rest are
    // lit as billboards.
    for (SpriteGroup& group : sprites_) {
        if (!enhanced_) {
            group.material = group.original;
            continue;
        }
        Material material = group.original;
        if (fire_look(group.index) == enhanced::FireSpriteLook::Masked) {
            material = enhanced::LookLighting::sprite_material(group.original,
                                                               Look::Enhanced);
            material.palette = fire_mask_palette_;
        } else if (group.self_lit) {
            material.shading = Shading::Unlit;
        } else {
            material = enhanced::LookLighting::sprite_material(group.original,
                                                               Look::Enhanced);
        }
        group.material = material;
    }
}

LevelInputs Level::as_loaded() const {
    LevelInputs in;
    if (water_) {
        in.water_surface = water_->surface();
    }
    return in;
}

void Level::capture(const LevelInputs& in, LevelFrame& frame,
                    float alpha) const {
    const behaviour::EntityPoses* poses = in.poses;
    frame.poses.resize(dynamic_.size());
    for (std::size_t i = 0; i < dynamic_.size(); ++i) {
        EntityPose pose;
        if (poses != nullptr &&
            poses->try_get_pose(dynamic_[i].offset, alpha, pose)) {
            frame.poses[i] = pose;
        } else {
            frame.poses[i] = EntityPose::rest();
        }
    }

    frame.hidden.clear();
    if (in.hidden_sprites != nullptr) {
        frame.hidden.insert(in.hidden_sprites->begin(),
                            in.hidden_sprites->end());
    }

    frame.shifts.clear();
    for (int off : jump_sprites_) {
        EntityPose pose;
        if (poses != nullptr && poses->try_get_pose(off, alpha, pose)) {
            frame.shifts[off] = pose.delta.transform_point(Vec3{});
        }
    }

    frame.water_surface = in.water_surface;
    frame.water_pass = in.water_pass;

    frame.drops.clear();
    if (in.drops != nullptr) {
        frame.drops = *in.drops;
    }

    frame.moon_way = moon != nullptr ? std::optional<Vec3>(moon->direction())
                                     : std::nullopt;

    // The clock is read here, on the simulation's side: the build only
    // reads the frame (a capture's or --freeze's fixed clock, else the
    // level's own).
    frame.clock_ms =
        in.clock_ms
            ? *in.clock_ms
            : std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - clock_start_)
                  .count();
}

// ---- Loading ----------------------------------------------------------------

std::unique_ptr<Level> Level::load(retroeng::render::Renderer& renderer,
                                   const GameData& data, int number,
                                   bool static_robots, const MapBlock* block,
                                   const MapFile* edited,
                                   mods::KeptSurfaces* kept) {
    std::optional<MapFile> parsed;
    if (edited == nullptr) {
        parsed = data.load_map(number);
        if (!parsed) {
            throw std::runtime_error(map_name(number) + " is not in " +
                                     data.map_archive() +
                                     " or does not parse.");
        }
    }
    const MapFile& map = edited != nullptr ? *edited : *parsed;

    if (block != nullptr) {
        return std::unique_ptr<Level>(
            new Level(renderer, data, number, map, *block, static_robots,
                      kept));
    }

    std::optional<MapBlock> baked = MapBaker::bake(data, number, edited);
    if (!baked) {
        throw std::runtime_error(map_name(number) + " does not bake.");
    }
    return std::unique_ptr<Level>(
        new Level(renderer, data, number, map, std::move(*baked),
                  static_robots, kept));
}

Level::~Level() = default;

Level::Level(retroeng::render::Renderer& renderer, const GameData& data,
             int number, MapFile map, MapBlock block, bool static_robots,
             mods::KeptSurfaces* kept)
    : renderer_(&renderer),
      kept_(kept),
      data_(&data),
      number_(number),
      load_id_(++loads),
      map_(std::move(map)),
      block_(std::move(block)),
      outdoor_(map_.is_outdoor()),
      clock_start_(std::chrono::steady_clock::now()) {
    const std::optional<Palette> palette_data = data.load_palette();
    if (!palette_data) {
        throw std::runtime_error(
            "No game palette (SKYNET.COL) in the data folder.");
    }

    std::array<std::uint8_t, 256 * 4> rgba{};
    for (int i = 0; i < 256; ++i) {
        rgba[static_cast<std::size_t>(i) * 4] =
            palette_data->r(i);
        rgba[static_cast<std::size_t>(i) * 4 + 1] =
            palette_data->g(i);
        rgba[static_cast<std::size_t>(i) * 4 + 2] =
            palette_data->b(i);
        rgba[static_cast<std::size_t>(i) * 4 + 3] = 255;
    }

    palette_ = renderer.create_palette(rgba.data(), rgba.size());
    // The same palette with its fire colours cut out: a burning sprite that
    // keeps its body under the enhanced look's flame.
    const std::vector<std::uint8_t> fire_mask =
        enhanced::FireFlames::mask_palette(
            formats::ByteSpan{rgba.data(), rgba.size()});
    fire_mask_palette_ =
        renderer.create_palette(fire_mask.data(), fire_mask.size());
    dos_sky_colour_ = clear_colour(*palette_data);
    sky_colour_ = dos_sky_colour_;
    haze_colour_ = enhanced::LookLighting::haze_colour(*palette_data);
    const std::optional<HazeTable> haze = data.load_haze();
    if (haze) {
        // Row 63 is the nearest step: the base level of everything drawn.
        haze_table_ = renderer.create_shade_table(
            haze->bytes().data(), haze->bytes().size(), HazeTable::steps - 1);
    }

    textures_ = std::make_unique<TextureStore>(&renderer, data);
    // The mods' hooks (TextureStore.cs asks Mods.ModContent and Mods.Materials
    // directly): HD textures with their relief layers, and the enhanced look's
    // materials, per record and per whole bank.
    const auto materials = std::make_shared<const mods::MaterialTable>(
        mods::Materials::current(data.game()));
    textures_->material_of_record = [materials](int bank, int record_id) {
        return materials->resolve(bank, record_id);
    };
    textures_->material_of_bank = [materials](int bank) {
        return materials->resolve_bank(bank);
    };
    textures_->hd_image = [](int bank, int record_id, bool opaque,
                             int width) -> std::optional<TextureStore::HdImage> {
        const std::shared_ptr<const mods::HdTexture> hd =
            mods::ModContent::texture(bank, record_id, opaque, width);
        if (!hd) {
            return std::nullopt;
        }
        TextureStore::HdImage image;
        image.width = hd->width;
        image.height = hd->height;
        image.rgba = hd->rgba;
        if (!hd->relief.empty()) {
            image.relief = hd->relief;
        }
        return image;
    };
    prefetch_hd(*textures_, block_);
    if (outdoor_) {
        if (auto fit = data.load_wld_for(number_)) {
            wld_ = std::move(fit->first);
        }
        if (wld_ && block_.terrain) {
            ground_ = std::make_unique<Terrain>(renderer, *textures_, palette_,
                                                *block_.terrain);
        }
    }

    if (!outdoor_ && haze) {
        shading_ =
            std::make_unique<IndoorShading>(map_, *haze, *palette_data);
        ambient_level_ = shading_->ambient_level();
    }

    water_ = WaterLevel::find(map_);
    if (water_) {
        water_look_ = WaterLook::load(data, *palette_data, *water_);
        build_water();
    }

    missing_ = block_.missing;
    if (static_robots) {
        missing_.insert(missing_.end(), block_.missing_robots.begin(),
                        block_.missing_robots.end());
    }

    model_count_ =
        static_robots ? block_.model_count_with_robots : block_.model_count;
    transfrm_ = BehaviourModel::load_transfrm(data);

    build_models(static_robots);
    build_replacements(static_robots);
    welded_world_ = {};
    build_sprites();
    find_start();
    if (outdoor_ && DuskMaps::contains(number_)) {
        build_dome();
    } else if (outdoor_) {
        build_stars();
        build_moon();
        build_night_sky();
    }
}

// ---- Building ---------------------------------------------------------------

void Level::build_water() {
    if (!water_look_ || !water_look_->remap) {
        return;
    }
    const std::vector<std::uint8_t>& remap = *water_look_->remap;
    water_table_ = renderer_->create_shade_table(remap.data(), remap.size());
}

void Level::build_models(bool static_robots) {
    const bool vertex_shade = shading_ != nullptr;
    for (const TextureRef& t : block_.model_textures) {
        textures_->get(t.bank, t.record, t.opaque);
    }

    for (const BlockDynamic& d : block_.dynamic) {
        Dynamic built;
        built.offset = d.offset;
        built.stages.reserve(d.stages.size());
        for (const auto& stage : d.stages) {
            built.stages.push_back(
                stage ? build_buckets(*renderer_, *textures_, palette_, *stage,
                                      vertex_shade)
                      : std::nullopt);
        }
        for (const auto& stage : built.stages) {
            built.at_rest.push_back(at_rest(stage));
        }
        dynamic_.push_back(std::move(built));
    }

    std::vector<BlockBucket> merged;
    const std::vector<BlockBucket>* source = &block_.world;
    if (static_robots) {
        for (const TextureRef& t : block_.robot_textures) {
            textures_->get(t.bank, t.record, t.opaque);
        }
        merged = merge(block_.world, block_.robots);
        source = &merged;
    }

    world_ = build_buckets(*renderer_, *textures_, palette_, *source,
                           vertex_shade, LevelDraw::World);

    // ENHANCED closes the props' slits (#101); ORIGINAL keeps DOS's mesh.
    enhanced::SeamWeld::Result seams = enhanced::SeamWeld::weld(block_.world);
    if (seams.moved == 0) {
        return;
    }
    char text[96];
    std::snprintf(text, sizeof(text),
                  "MAP.%03d: %d seam corners welded in the enhanced look",
                  number_, seams.moved);
    retroeng::Log::info("Level", text);
    welded_world_ = std::move(seams.buckets);
    std::vector<BlockBucket> welded_merged;
    const std::vector<BlockBucket>* welded = &welded_world_;
    if (static_robots) {
        welded_merged = merge(welded_world_, block_.robots);
        welded = &welded_merged;
    }
    world_enhanced_ = build_buckets(*renderer_, *textures_, palette_,
                                    *welded, vertex_shade, LevelDraw::World);
}

void Level::prefetch_hd(TextureStore& textures, const MapBlock& block) {
    if (!ModContent::has_textures()) {
        return;
    }

    std::vector<mods::TextureKey> wanted;
    const auto add = [&wanted, &textures](int bank, int record, bool opaque) {
        wanted.push_back(mods::TextureKey{bank, record, opaque,
                                          textures.record_width(bank, record)});
    };
    for (const TextureRef& t : block.model_textures) {
        add(t.bank, t.record, t.opaque);
    }
    for (const TextureRef& t : block.robot_textures) {
        add(t.bank, t.record, t.opaque);
    }
    for (const TextureRef& t : block.sprite_textures) {
        add(t.bank, t.record, t.opaque);
    }
    if (block.outdoor) {
        const formats::TextureBank* tiles = textures.bank(Terrain::tile_bank);
        const int count =
            tiles != nullptr ? static_cast<int>(tiles->records().size()) : 0;
        for (int record = 0; record < count; ++record) {
            add(Terrain::tile_bank, record, true);
        }
    }
    ModContent::prefetch(wanted);
}

void Level::build_replacements(bool static_robots) {
    if (!ModContent::has_models()) {
        return;
    }

    const auto started = std::chrono::steady_clock::now();
    std::set<HiddenCorner> hidden;
    std::map<std::string, std::vector<Mat4>, NameLess> placed;
    std::map<std::string, std::optional<mods::LodMesh>, NameLess> meshes;

    // A replacement's mesh, one per model, in the DOS model's space (sized to
    // its box).
    const auto mesh_of = [&](const std::string& name,
                             const ModelReplacement& replacement,
                             const std::vector<ModelSurface>& surfaces)
        -> const std::optional<mods::LodMesh>& {
        auto found = meshes.find(name);
        if (found == meshes.end()) {
            Vec3 min{std::numeric_limits<float>::max(),
                     std::numeric_limits<float>::max(),
                     std::numeric_limits<float>::max()};
            Vec3 max{std::numeric_limits<float>::lowest(),
                     std::numeric_limits<float>::lowest(),
                     std::numeric_limits<float>::lowest()};
            for (const ModelSurface& surface : surfaces) {
                for (const Vertex& vertex : surface.vertices) {
                    min.x = std::min(min.x, vertex.position.x);
                    min.y = std::min(min.y, vertex.position.y);
                    min.z = std::min(min.z, vertex.position.z);
                    max.x = std::max(max.x, vertex.position.x);
                    max.y = std::max(max.y, vertex.position.y);
                    max.z = std::max(max.z, vertex.position.z);
                }
            }
            const Mat4 placement = replacement.sidecar.placement(
                replacement.model, std::pair<Vec3, Vec3>{min, max});
            found = meshes
                        .emplace(name, mods::LodMesh::build(
                                           *renderer_, palette_, replacement,
                                           placement, kept_))
                        .first;
        }
        return found->second;
    };

    // A DOS model's surfaces as MapBaker places them: the objects' archive
    // first, frame 0.
    std::map<std::string, std::optional<std::vector<ModelSurface>>, NameLess>
        dos_models;
    PropModels inputs(*data_);
    const auto dos = [&](const std::string& name)
        -> const std::optional<std::vector<ModelSurface>>& {
        auto found = dos_models.find(name);
        if (found == dos_models.end()) {
            std::optional<std::vector<ModelSurface>> surfaces;
            if (std::optional<std::vector<std::uint8_t>> bytes =
                    inputs.read(name + ".3D")) {
                if (std::optional<Model3D> model = Model3D::parse(ByteSpan{*bytes})) {
                    surfaces = ModelMesh::surfaces(*model, *textures_);
                }
            }
            found = dos_models.emplace(name, std::move(surfaces)).first;
        }
        return found->second;
    };

    const auto match = [](const SurfaceKey& key, const Vec3& p) {
        return HiddenCorner{
            key, static_cast<int>(std::nearbyint(p.x * match_scale)),
            static_cast<int>(std::nearbyint(p.y * match_scale)),
            static_cast<int>(std::nearbyint(p.z * match_scale))};
    };

    for (const MapEntity& e : map_.entities()) {
        if (e.variant() != MapEntityVariant::Mesh || e.name_index < 0 ||
            e.name_index >= static_cast<int>(map_.names().size())) {
            continue;
        }

        const std::string name = map_.entity_name(e);
        if (name.empty()) {
            continue;
        }

        const Mat4 world = BehaviourModel::placement(
            BehaviourModel::euler(e), BehaviourModel::position(e));
        if (BehaviourModel::is_dynamic(map_, e, transfrm_)) {
            // A mover, wreck or destructible: its own mesh per stage, so
            // nothing to hide.
            std::vector<std::optional<mods::LodMesh>> stages;
            for (const std::string& stage_name :
                 BehaviourModel::stage_meshes(map_, e, transfrm_)) {
                const std::shared_ptr<const ModelReplacement> replacement =
                    ModContent::model(stage_name);
                if (!replacement || !replacement->covers(0)) {
                    stages.push_back(std::nullopt);
                    continue;
                }
                const auto& surfaces = dos(stage_name);
                stages.push_back(surfaces && !surfaces->empty()
                                     ? mesh_of(stage_name, *replacement,
                                               *surfaces)
                                     : std::nullopt);
            }
            bool any = false;
            for (const auto& stage : stages) {
                any |= stage.has_value();
            }
            if (any) {
                DynamicReplacement entry;
                entry.placed = world;
                entry.levels.assign(stages.size(), -1);
                entry.stages = std::move(stages);
                dynamic_replacements_[e.file_offset] = std::move(entry);
                ++replaced_props_;
            }
            continue;
        }

        const std::shared_ptr<const ModelReplacement> replacement =
            ModContent::model(name);
        if (!replacement || !replacement->covers(0)) {
            continue;
        }
        const auto& surfaces = dos(name);
        if (!surfaces || surfaces->empty()) {
            continue;
        }

        for (const ModelSurface& surface : *surfaces) {
            for (const Vertex& vertex : surface.vertices) {
                hidden.insert(
                    match(surface.key, world.transform_point(vertex.position)));
            }
        }

        placed[name].push_back(world);
    }

    for (const auto& [name, at] : placed) {
        const std::shared_ptr<const ModelReplacement> replacement =
            ModContent::model(name);
        const auto surfaces = dos_models.find(name);
        if (!replacement || surfaces == dos_models.end() || !surfaces->second) {
            continue;
        }
        if (const std::optional<mods::LodMesh>& mesh =
                mesh_of(name, *replacement, *surfaces->second)) {
            replacements_.push_back(Replacement{*mesh, at, {}, {}});
            replacements_.back().levels.assign(at.size(), -1);
            replaced_props_ += static_cast<int>(at.size());
        }
    }

    if (replaced_props_ == 0) {
        return;
    }

    int removed = 0;
    // The welded world when build_models closed seams.
    const std::vector<BlockBucket>& base =
        welded_world_.empty() ? block_.world : welded_world_;
    std::vector<BlockBucket> world2;
    world2.reserve(base.size());
    for (const BlockBucket& bucket : base) {
        BlockBucket kept =
            without(bucket, bucket_surface_key(*textures_, bucket), hidden);
        removed += (static_cast<int>(bucket.indices.size()) -
                    static_cast<int>(kept.indices.size())) /
                   3;
        world2.push_back(std::move(kept));
    }

    std::vector<BlockBucket> merged;
    const std::vector<BlockBucket>* buckets = &world2;
    if (static_robots) {
        merged = merge(world2, block_.robots);
        buckets = &merged;
    }
    // Nothing hidden (only dynamic props replaced): the welded world mesh
    // serves, else the DOS one serves both looks.
    if (removed > 0) {
        world_enhanced_ = build_buckets(*renderer_, *textures_, palette_,
                                        *buckets, shading_ != nullptr,
                                        LevelDraw::World);
    } else if (!world_enhanced_) {
        world_enhanced_ = world_;
    }
    hidden_triangles_ = removed;

    int built_models = 0;
    for (const auto& [name, mesh] : meshes) {
        (void)name;
        if (mesh) {
            ++built_models;
        }
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    char text[256];
    std::snprintf(text, sizeof(text),
                  "MAP.%03d: %d props (%zu of them dynamic) of %d models "
                  "replaced in the enhanced look (%d DOS triangles hidden) "
                  "in %lld ms",
                  number_, replaced_props_, dynamic_replacements_.size(),
                  built_models, removed, static_cast<long long>(elapsed));
    retroeng::Log::info("Mods", text);
}

BlockBucket Level::without(const BlockBucket& bucket, const SurfaceKey& key,
                           const std::set<HiddenCorner>& hidden) {
    const std::size_t triangles = bucket.indices.size() / 3;
    std::vector<bool> keep(triangles, true);
    bool any = false;
    for (std::size_t t = 0; t < triangles; ++t) {
        const auto is_hidden = [&](std::size_t corner) {
            const Vertex& vertex = bucket.vertices[bucket.indices[t * 3 + corner]];
            return hidden.find(HiddenCorner{
                       key,
                       static_cast<int>(std::nearbyint(vertex.position.x *
                                                       match_scale)),
                       static_cast<int>(std::nearbyint(vertex.position.y *
                                                       match_scale)),
                       static_cast<int>(std::nearbyint(vertex.position.z *
                                                       match_scale))}) !=
                   hidden.end();
        };
        keep[t] = !(is_hidden(0) && is_hidden(1) && is_hidden(2));
        any |= !keep[t];
    }

    if (!any) {
        return bucket;
    }

    BlockBucket out = bucket;
    out.indices.clear();
    out.indices.reserve(bucket.indices.size());
    out.pieces.clear();
    out.pieces.reserve(bucket.pieces.size());
    for (const baking::BlockPiece& piece : bucket.pieces) {
        const int first = static_cast<int>(out.indices.size());
        for (int i = piece.first; i < piece.first + piece.count; i += 3) {
            if (keep[static_cast<std::size_t>(i) / 3]) {
                out.indices.push_back(bucket.indices[static_cast<std::size_t>(i)]);
                out.indices.push_back(
                    bucket.indices[static_cast<std::size_t>(i) + 1]);
                out.indices.push_back(
                    bucket.indices[static_cast<std::size_t>(i) + 2]);
            }
        }
        if (static_cast<int>(out.indices.size()) > first) {
            out.pieces.push_back(baking::BlockPiece{
                piece.cell_x, piece.cell_z, first,
                static_cast<int>(out.indices.size()) - first, piece.min,
                piece.max});
        }
    }

    if (bucket.pieces.empty()) {
        for (std::size_t t = 0; t < triangles; ++t) {
            if (keep[t]) {
                out.indices.push_back(bucket.indices[t * 3]);
                out.indices.push_back(bucket.indices[t * 3 + 1]);
                out.indices.push_back(bucket.indices[t * 3 + 2]);
            }
        }
    }

    return out;
}

void Level::build_sprites() {
    const std::array<Vertex, 4> quad_vertices{
        Vertex{Vec3{-0.5f, -0.5f, 0.0f}, Vec2{0.0f, 1.0f}},
        Vertex{Vec3{0.5f, -0.5f, 0.0f}, Vec2{1.0f, 1.0f}},
        Vertex{Vec3{0.5f, 0.5f, 0.0f}, Vec2{1.0f, 0.0f}},
        Vertex{Vec3{-0.5f, 0.5f, 0.0f}, Vec2{0.0f, 0.0f}},
    };
    static constexpr std::uint16_t quad_indices[6] = {0, 1, 2, 0, 2, 3};
    const MeshHandle quad =
        renderer_->create_mesh(quad_vertices.data(), quad_vertices.size(),
                               quad_indices, 6);
    const RenderState state{retroeng::render::queues::alpha_test, Cull::None};

    for (const TextureRef& t : block_.sprite_textures) {
        textures_->get(t.bank, t.record, t.opaque);
    }

    for (const BlockSpriteGroup& g : block_.sprites) {
        std::optional<GpuTexture> texture =
            textures_->get(g.index >> 7, g.index & 0x7F, false);
        if (!texture) {
            continue;
        }

        Material material{texture->handle, palette_, Vec4::one(),
                          texture->frames, state};
        // Indoors the sprites take the room's ambient, except the fires DOS
        // draws at full light.
        if (!outdoor_ && shading_ != nullptr &&
            !FireSprites::full_bright(g.index)) {
            material.shade = ambient_level_;
        }

        SpriteGroup group;
        group.quad = quad;
        group.material = material;
        group.texture = *texture;
        group.phase = g.phase;
        group.sprites = g.sprites;
        group.scratch.resize(g.sprites.size());
        group.original = material;
        group.self_lit = FireSprites::is_fire(g.index);
        group.index = g.index;
        sprites_.push_back(std::move(group));

        for (const BlockSprite& s : g.sprites) {
            // A jump act moves its billboard (capture's shifts).
            const formats::MapEntity* e = map_.try_get_entity_at(s.offset);
            if (e != nullptr && behaviour::ActRules::is_mover(e->act_type) &&
                behaviour::ActRules::mover(e->act_type)->family ==
                    behaviour::MoverFamily::Jump) {
                jump_sprites_.push_back(s.offset);
            }

            // The enhanced look's flames rise from each fire's foot.

            if (std::optional<enhanced::FireFlame> flame = enhanced::FireFlames::of(
                    g.index, s.centre - Vec3{0.0f, s.size.y / 2.0f, 0.0f},
                    s.size.x, s.size.y, s.offset)) {
                fire_sprites_.emplace_back(s.offset, *flame);
            }
        }
    }
}

void Level::build_dome() {
    std::optional<Model3D> model;
    if (data_->exists("MDMDOBJS.BSA")) {
        try {
            std::unique_ptr<formats::BsaArchive> objects =
                data_->open_archive("MDMDOBJS.BSA");
            std::optional<std::vector<std::uint8_t>> bytes =
                objects->read("SKY_SKY.3D");
            if (bytes && !bytes->empty()) {
                model = Model3D::parse(ByteSpan{*bytes});
            }
        } catch (const std::exception&) {
            model.reset();
        }
    }
    if (!model) {
        missing_.push_back("SKY_SKY.3D");
        return;
    }

    const RenderState state{retroeng::render::queues::background, Cull::Back,
                            retroeng::render::Blend::Opaque, Depth::Off,
                            retroeng::render::Winding::Default, true};
    sky_ = ModelMesh::build(*renderer_, *model, *textures_, palette_, state,
                            false, Shading::Unlit);

    // The enhanced look's dusk sun: where the dome's sky is brightest.
    if (const std::optional<Palette> palette_data = data_->load_palette()) {
        dusk_sun_ = enhanced::LookLighting::dusk_sun_direction(
            *model,
            [this](int bank, int record) {
                return textures_->record(bank, record);
            },
            *palette_data);
    }
    build_dusk_sky();
}

void Level::build_dusk_sky() {
    using enhanced::SunsetSky;
    using enhanced::SunsetTable;

    const enhanced::SunsetLook look = SunsetTable::at(number_);
    const Vec3 sun = SunsetSky::sun_of(dusk_sun_,
                                       enhanced::LookLighting::moon_light_direction(),
                                       look.sun_elevation);
    const enhanced::SkyMesh mesh = SunsetSky::mesh(look, sun);
    dusk_sky_ = renderer_->create_mesh(mesh.vertices.data(), mesh.vertices.size(),
                                       mesh.indices.data(), mesh.indices.size());
    dusk_sky_indices_ = static_cast<int>(mesh.indices.size());
    dusk_sky_material_ = Material::flat(Vec4::one(), RenderState::sky());
    dusk_sky_material_.shading = Shading::Unlit;
    dusk_sky_material_.unfogged = true;
    // The depth cue's haze takes its horizon's colour, so the far terrain fades
    // into the sky.
    haze_colour_ = SunsetSky::haze_of(look);
}

void Level::build_stars() {
    const std::optional<Palette> palette_data = data_->load_palette();
    if (!palette_data) {
        return;
    }

    int r = star_seed;
    const auto next = [&r]() {
        r = (r & 0xffff) * 0x31d % 0x1003;
        return r;
    };

    star_directions_.resize(star_count);
    star_tints_.resize(star_count);
    for (int i = 0; i < star_count; ++i) {
        int colour = 0;
        int a = 0;
        int b = 0;
        do {
            colour = std::clamp((next() & 0xf) + 0x55, 0x50, 0x5f);
            a = next() & 0x7ff;
            b = next() & 0x7ff;
        } while (!(b >= 0x400 && a < 0x400));

        const float ta = static_cast<float>(a) * tau / 2048.0f;
        const float tb = static_cast<float>(b) * tau / 2048.0f;
        // DOS (x, y, z) -> (x, -y, -z).
        star_directions_[static_cast<std::size_t>(i)] =
            Vec3{std::sin(ta) * std::cos(tb),
                 -std::sin(ta) * std::sin(tb), -std::cos(ta)}
                .normalized();
        star_tints_[static_cast<std::size_t>(i)] = Vertex::rgba(
            palette_data->r(colour), palette_data->g(colour),
            palette_data->b(colour), 255);
    }

    star_indices_.resize(static_cast<std::size_t>(star_count) * 6);
    for (int i = 0; i < star_count; ++i) {
        const std::uint16_t at = static_cast<std::uint16_t>(i * 4);
        const std::uint16_t indices[6] = {at,
                                          static_cast<std::uint16_t>(at + 1),
                                          static_cast<std::uint16_t>(at + 2),
                                          at,
                                          static_cast<std::uint16_t>(at + 2),
                                          static_cast<std::uint16_t>(at + 3)};
        std::copy(indices, indices + 6,
                  star_indices_.begin() + static_cast<std::ptrdiff_t>(i) * 6);
    }

    star_pixel_ = 0.0f;
    const std::vector<Vertex> vertices = star_vertices(1.0f);
    stars_ = renderer_->create_mesh(vertices.data(), vertices.size(),
                                    star_indices_.data(), star_indices_.size());
    star_material_ = Material::flat(Vec4::one(), RenderState::sky());
    star_material_.shading = Shading::Unlit;
}

void Level::build_moon() {
    const std::optional<GpuTexture> texture =
        textures_->get(moon_bank, moon_record, false);
    if (!texture) {
        char text[64];
        std::snprintf(text, sizeof(text), "TEXTURE.%d record %d", moon_bank,
                      moon_record);
        missing_.push_back(text);
        return;
    }

    moon_texels_ = Vec2{static_cast<float>(texture->width),
                        static_cast<float>(texture->height)};
    moon_drawn_ = moon_direction();
    const std::vector<Vertex> vertices = moon_vertices(moon_drawn_);
    moon_ = renderer_->create_mesh(vertices.data(), vertices.size(),
                                   moon_indices.data(), moon_indices.size());
    const RenderState state{retroeng::render::queues::background, Cull::None,
                            retroeng::render::Blend::Opaque, Depth::Off,
                            retroeng::render::Winding::Default, true};
    moon_material_ = Material{texture->handle, palette_, Vec4::one(),
                              texture->frames, state, Shading::Unlit};
    moon_material_.unfogged = true;
}

void Level::build_night_sky() {
    using enhanced::NightSkyTable;
    using enhanced::StarrySky;

    if (moon_.is_none()) {
        return;
    }

    const enhanced::NightLook look = NightSkyTable::at(number_);

    // The DOS stars' ways and palette tints (linear), the ones StarrySky
    // brightens and enlarges.
    std::vector<std::pair<Vec3, Vec3>> dos;
    dos.reserve(star_directions_.size());
    for (std::size_t i = 0; i < star_directions_.size(); ++i) {
        const std::uint32_t tint = star_tints_[i];
        dos.emplace_back(
            star_directions_[i],
            Vec3{retroeng::render::srgb::to_linear(
                     static_cast<float>(tint & 0xffu) / 255.0f),
                 retroeng::render::srgb::to_linear(
                     static_cast<float>((tint >> 8) & 0xffu) / 255.0f),
                 retroeng::render::srgb::to_linear(
                     static_cast<float>((tint >> 16) & 0xffu) / 255.0f)});
    }

    night_stars_ = StarrySky::stars(look, dos);
    const StarrySky::StarMesh stars =
        StarrySky::star_mesh(night_stars_, star_distance, 1.0f);
    night_star_mesh_ = renderer_->create_mesh(
        stars.vertices.data(), stars.vertices.size(), stars.indices.data(),
        stars.indices.size());
    night_star_indices_ = stars.indices;
    night_pixel_ = 0.0f;

    const StarrySky::BandMesh band =
        StarrySky::band_mesh(look, star_distance);
    night_band_ = renderer_->create_mesh(band.vertices.data(),
                                         band.vertices.size(),
                                         band.indices.data(),
                                         band.indices.size());
    night_band_indices_ = static_cast<int>(band.indices.size());
    const RenderState state{retroeng::render::queues::background, Cull::None,
                            retroeng::render::Blend::Add,
                            retroeng::render::Depth::Off,
                            retroeng::render::Winding::Default, true};
    night_added_ = Material::flat(Vec4::one(), state);
    night_added_.shading = Shading::Unlit;
    night_added_.unfogged = true;

    // The stars and the moon are textured quads: their soft dot and disc are
    // texels, so a star is 2 triangles and the moon 2.
    night_star_material_ = night_added_;
    night_star_material_.texture = night_image(StarrySky::star_dot_image(),
                                               StarrySky::star_dot_side);
    night_star_material_.palette = palette_;

    // The moon's near side (the LRO grey); without it an even grey.
    const std::vector<std::uint8_t> grey = enhanced::moon_near_side();
    const std::vector<std::uint8_t>* albedo = grey.empty() ? nullptr : &grey;
    const int side =
        albedo == nullptr
            ? 0
            : static_cast<int>(std::lround(std::sqrt(
                  static_cast<double>(albedo->size()))));
    night_moon_material_ = night_added_;
    night_moon_material_.texture =
        night_image(StarrySky::moon_image(look, albedo, side),
                    StarrySky::moon_image_side);
    night_moon_material_.palette = palette_;

    const enhanced::MoonMesh moon = StarrySky::moon_mesh();
    moon_places_ = moon.places;
    moon_uvs_ = moon.uvs;
    night_moon_way_ = moon_drawn_;
    const std::vector<Vertex> vertices = night_moon_vertices(night_moon_way_);
    night_moon_ = renderer_->create_mesh(
        vertices.data(), vertices.size(), moon.indices.data(),
        moon.indices.size());
    night_moon_indices_ = moon.indices;

    retroeng::Log::info(
        "Render", "Night sky " + std::to_string(number_) + ": " +
                       std::to_string(night_stars_.size()) +
                       " stars, the Milky Way, the moon" +
                       (albedo == nullptr ? " (an even grey)" : ""));
}

void Level::draw_night_sky(const LevelFrame& frame, float pixel_angle) {
    renderer_->draw(night_band_, 0, night_band_indices_, night_added_);

    if (std::abs(pixel_angle - night_pixel_) > 1e-7f) {
        night_pixel_ = pixel_angle;
        const enhanced::StarrySky::StarMesh stars = enhanced::StarrySky::star_mesh(
            night_stars_, star_distance,
            star_distance * std::tan(pixel_angle));
        renderer_->update_mesh(night_star_mesh_, stars.vertices.data(),
                               stars.vertices.size(), stars.indices.data(),
                               stars.indices.size());
        night_star_indices_ = stars.indices;
    }

    renderer_->draw(night_star_mesh_, 0,
                    static_cast<int>(night_star_indices_.size()),
                    night_star_material_);

    const Vec3 way = frame.moon_way ? *frame.moon_way : moon_direction();
    if (way != night_moon_way_) {
        night_moon_way_ = way;
        const std::vector<Vertex> vertices = night_moon_vertices(way);
        renderer_->update_mesh(night_moon_, vertices.data(), vertices.size(),
                               night_moon_indices_.data(),
                               night_moon_indices_.size());
    }

    renderer_->draw(night_moon_, 0,
                    static_cast<int>(night_moon_indices_.size()),
                    night_moon_material_);
}

TextureHandle Level::night_image(const std::vector<std::uint8_t>& rgba,
                                 int side) {
    // A 1 x 1 index texture (index 1: not see-through) given the image as its
    // HD colour texture, which the enhanced look samples filtered.
    const std::uint8_t index = 1;
    const TextureHandle texture =
        renderer_->create_index_texture(1, 1, &index, 1);
    renderer_->replace_texture(texture, side, side, rgba.data(), rgba.size(),
                               nullptr, 0,
                               retroeng::render::HdPixels::Released);
    return texture;
}

std::vector<Vertex> Level::night_moon_vertices(const Vec3& d) const {
    const float w = moon_distance * moon_texels_.x / dos_focal / 2.0f;
    const float h = moon_distance * moon_texels_.y * dos_pixel_aspect /
                    dos_focal / 2.0f;
    const Vec3 right =
        retroeng::cross(Vec3{0.0f, 1.0f, 0.0f}, -d).normalized();
    const Vec3 up = retroeng::cross(-d, right).normalized();
    const Vec3 c = d * moon_distance;
    std::vector<Vertex> vertices(moon_places_.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Vec2 p = moon_places_[i];
        vertices[i] = Vertex{c + right * (p.x * w) + up * (p.y * h),
                             moon_uvs_[i], 0xffffffffu};
    }
    return vertices;
}

void Level::find_start() {
    std::optional<Vec3> start;
    std::vector<Vec3> facing;
    Vec3 sum{0.0f, 0.0f, 0.0f};
    int n = 0;
    for (const MapEntity& e : map_.entities()) {
        if (e.variant() == MapEntityVariant::Sprite && e.marker_type == 0) {
            if (!start) {
                start = Vec3{static_cast<float>(e.x),
                             -static_cast<float>(e.y + 0x10),
                             -static_cast<float>(e.z)};
            }
        } else if (e.variant() == MapEntityVariant::Sprite &&
                   e.marker_type == 1) {
            facing.push_back(Vec3{static_cast<float>(e.x),
                                  -static_cast<float>(e.y + 0x10),
                                  -static_cast<float>(e.z)});
        }

        if (e.variant() == MapEntityVariant::Mesh) {
            sum += Vec3{static_cast<float>(e.x), -static_cast<float>(e.y),
                        -static_cast<float>(e.z)};
            ++n;
        }
    }

    if (start) {
        float yaw = 0.0f;
        if (!facing.empty()) {
            const Vec3* nearest = nullptr;
            float least = std::numeric_limits<float>::max();
            for (const Vec3& f : facing) {
                const Vec3 d = f - *start;
                const float distance = retroeng::dot(d, d);
                if (distance < least) {
                    least = distance;
                    nearest = &f;
                }
            }
            const Vec3 d = *nearest - *start;
            yaw = std::atan2(-d.x, -d.z);
        }
        start_ = *start;
        start_yaw_ = yaw;
        has_start_ = true;
        return;
    }

    const Vec3 centre =
        n > 0 ? sum / static_cast<float>(n)
              : Vec3{128.0f * 256.0f, 0.0f,
                     128.0f * 256.0f -
                         static_cast<float>(WldTerrain::z_flip_k)};
    const float ground = wld_ ? static_cast<float>(
                                    wld_->height_at(centre.x, -centre.z))
                              : centre.y;
    start_ = Vec3{centre.x, ground + 1000.0f, centre.z};
    start_yaw_ = 0.0f;
    has_start_ = false;
}

std::vector<Vertex> Level::star_vertices(float size) const {
    std::vector<Vertex> vertices(
        static_cast<std::size_t>(star_count) * 4);
    for (int i = 0; i < star_count; ++i) {
        const Vec3 d = star_directions_[static_cast<std::size_t>(i)];
        const Vec3 up = std::abs(d.y) < 0.99f ? Vec3{0.0f, 1.0f, 0.0f}
                                              : Vec3{1.0f, 0.0f, 0.0f};
        const Vec3 u = retroeng::cross(up, d).normalized() * size;
        const Vec3 v = retroeng::cross(d, u).normalized() * size;
        const Vec3 c = d * star_distance;
        const std::uint32_t tint =
            star_tints_[static_cast<std::size_t>(i)];
        const std::size_t at = static_cast<std::size_t>(i) * 4;
        vertices[at] = Vertex{c - (u + v) / 2.0f, Vec2{0.0f, 0.0f}, tint};
        vertices[at + 1] =
            Vertex{c + (u - v) / 2.0f, Vec2{0.0f, 0.0f}, tint};
        vertices[at + 2] =
            Vertex{c + (u + v) / 2.0f, Vec2{0.0f, 0.0f}, tint};
        vertices[at + 3] =
            Vertex{c - (u - v) / 2.0f, Vec2{0.0f, 0.0f}, tint};
    }
    return vertices;
}

std::vector<Vertex> Level::moon_vertices(const Vec3& d) const {
    const float w = moon_distance * moon_texels_.x / dos_focal;
    const float h =
        moon_distance * moon_texels_.y * dos_pixel_aspect / dos_focal;
    const Vec3 right =
        retroeng::cross(Vec3{0.0f, 1.0f, 0.0f}, -d).normalized() * (w / 2.0f);
    const Vec3 up = retroeng::cross(-d, right).normalized() * (h / 2.0f);
    const Vec3 c = d * moon_distance;
    return {
        Vertex{c - right - up, Vec2{0.0f, 1.0f}},
        Vertex{c + right - up, Vec2{1.0f, 1.0f}},
        Vertex{c + right + up, Vec2{1.0f, 0.0f}},
        Vertex{c - right + up, Vec2{0.0f, 0.0f}},
    };
}

// ---- Drawing ----------------------------------------------------------------

void Level::draw(const LevelInputs& in, const Vec3& eye, float pixel_angle) {
    capture(in, frame_);
    draw(frame_, eye, pixel_angle);
}

void Level::draw(const LevelFrame& frame, const Vec3& eye,
                 float pixel_angle) {
    const std::int64_t time = frame.clock_ms;
    if (!sets_made_) {
        make_sets();
    }
    // The mod models' levels of detail are picked from this eye (the robots'
    // too, drawn after).
    lod_view_ = mods::LodView::of(
        eye, pixel_angle * static_cast<float>(renderer_->target().height));
    // The enhanced look's own sky: the dusk sphere in place of the dome, the
    // night's stars, Milky Way and moon in place of the DOS ones.
    if (enhanced_ && !dusk_sky_.is_none()) {
        renderer_->draw(dusk_sky_, 0, dusk_sky_indices_, dusk_sky_material_);
    } else if (sky_) {
        frame_parts(sky_set_, sky_items_, *sky_, time);
        sky_set_.draw();
    }

    const bool night_shown = enhanced_ && !night_moon_.is_none();
    if (night_shown) {
        draw_night_sky(frame, pixel_angle);
    }

    if (!stars_.is_none() && !night_shown) {
        if (std::abs(pixel_angle - star_pixel_) > 1e-7f) {
            star_pixel_ = pixel_angle;
            const std::vector<Vertex> vertices = star_vertices(
                star_distance * std::tan(pixel_angle));
            renderer_->update_mesh(stars_, vertices.data(), vertices.size(),
                                   star_indices_.data(),
                                   star_indices_.size());
        }
        renderer_->draw(stars_, 0, static_cast<int>(star_indices_.size()),
                        star_material_);
    }

    if (!moon_.is_none() && !night_shown) {
        // The shot moon falls (NightMoon): the quad follows its way.
        const Vec3 way =
            frame.moon_way ? *frame.moon_way : moon_direction();
        if (way != moon_drawn_) {
            moon_drawn_ = way;
            const std::vector<Vertex> vertices = moon_vertices(way);
            renderer_->update_mesh(moon_, vertices.data(), vertices.size(),
                                   moon_indices.data(), moon_indices.size());
        }
        renderer_->draw(moon_, 0, 6, moon_material_);
    }

    const float far_clip = outdoor_ || far_override
                               ? far()
                               : std::numeric_limits<float>::max();
    if (!hide_ground && !hide_solids && ground_) {
        ground_->draw(*renderer_, eye, far_clip);
    }

    if (hide_solids) {
        // The editor's FLAT look draws them.
    } else if (enhanced_ && world_enhanced_) {
        // The enhanced look with replacement models or welded seams: the
        // world without the static props they replace.
        frame_parts(enhanced_set_, enhanced_items_, *world_enhanced_, time);
        draw_replacements();
        enhanced_set_.draw();
    } else if (world_) {
        frame_parts(world_set_, world_items_, *world_, time);
        world_set_.draw();
    }

    if (!hide_solids) {
        draw_movers(frame, time);
    }

    draw_water(frame);

    for (SpriteGroup& group : sprites_) {
        if (draw_sprite_models(group, frame, time)) {
            continue;
        }

        if (enhanced_ &&
            fire_look(group.index) == enhanced::FireSpriteLook::Hidden) {
            // The enhanced look draws its flame instead (below).
            continue;
        }

        std::size_t n = 0;
        for (const BlockSprite& sprite : group.sprites) {
            if (frame.hidden.find(sprite.offset) != frame.hidden.end()) {
                continue;
            }
            Vec3 centre = sprite.centre;
            const auto shift = frame.shifts.find(sprite.offset);
            if (shift != frame.shifts.end()) {
                centre += shift->second;
            }
            // Turned about Y to face the eye (the fixed-Y billboard).
            const float angle =
                std::atan2(eye.x - centre.x, eye.z - centre.z);
            group.scratch[n++] = Instance{billboard(sprite.size, angle, centre)};
        }

        if (n > 0) {
            renderer_->draw_instanced(group.quad, 0, 6, group.material,
                                      group.scratch.data(), n,
                                      Mat4::identity(),
                                      group.texture.frame_at(time,
                                                             group.phase));
        }
    }

    // The enhanced look's stars twinkle and its air moves by the level's
    // clock.
    const float seconds = static_cast<float>(time) / 1000.0f;
    renderer_->set_effect_time(seconds);
    if (enhanced_ && flames && enhanced::FireFlames::burns(particles) &&
        renderer_->lighting().has_value()) {
        flames_now_.clear();
        for (const auto& fire : fire_sprites_) {
            if (frame.hidden.find(fire.first) == frame.hidden.end()) {
                flames_now_.push_back(fire.second);
            }
        }
        fire_flames_.draw(*renderer_, flames_now_, particles, eye, seconds,
                          outdoor_);
    }

    if (enhanced_ && particles != ParticleLevel::Off &&
        renderer_->lighting().has_value()) {
        std::vector<std::pair<int, Vec3>> dropped;
        dropped.reserve(frame.drops.size());
        for (const DroppedSprite& drop : frame.drops) {
            dropped.emplace_back(drop.sprite, drop.at);
        }
        const std::vector<enhanced::SmokeSource> sources =
            enhanced::Atmosphere::sources_of(block_.lamps, dropped);
        atmosphere_.draw(*renderer_, *renderer_->lighting(), particles,
                         outdoor_, eye, seconds, sources);
    }
}

void Level::make_sets() {
    // In the order the immediate draws ran: each set's items are its loop's
    // draws, hidden ones keeping their place.
    using retroeng::render::SetKind;
    using retroeng::render::Shown;
    sets_made_ = true;
    sky_set_ = KeptSet(*renderer_, SetKind::Meshes);
    world_set_ = KeptSet(*renderer_, SetKind::Meshes);
    enhanced_set_ = KeptSet(*renderer_, SetKind::Meshes);
    movers_set_ = KeptSet(*renderer_, SetKind::Meshes);
    if (sky_) {
        sky_items_ = sky_set_.add(*sky_, Mat4::identity());
    }
    if (world_) {
        world_items_ = world_set_.add(*world_, Mat4::identity());
    }
    if (world_enhanced_) {
        enhanced_items_ = enhanced_set_.add(*world_enhanced_, Mat4::identity());
    }

    // Every level of each placed copy; draw_replacements shows the one
    // picked.
    for (Replacement& replacement : replacements_) {
        replacement.items.clear();
        for (const Mat4& world : replacement.placements) {
            std::vector<ItemRun> levels;
            for (const ModelMesh& mesh : replacement.mesh.all()) {
                levels.push_back(enhanced_set_.add(mesh, world, Shown::Hidden));
            }
            replacement.items.push_back(std::move(levels));
        }
    }

    // Each mover's stages, then its replacement's stages and levels; one run
    // is shown at a time.
    for (Dynamic& entry : dynamic_) {
        entry.stage_items.clear();
        entry.replaced_items.clear();
        entry.showing = ItemRun{};
        for (const std::optional<ModelMesh>& stage : entry.stages) {
            entry.stage_items.push_back(
                stage ? movers_set_.add(*stage, Mat4::identity(), Shown::Hidden)
                      : ItemRun{});
        }

        const auto found = dynamic_replacements_.find(entry.offset);
        if (found == dynamic_replacements_.end()) {
            continue;
        }
        for (const std::optional<mods::LodMesh>& stage :
             found->second.stages) {
            std::vector<ItemRun> levels;
            if (stage) {
                for (const ModelMesh& mesh : stage->all()) {
                    levels.push_back(movers_set_.add(mesh, found->second.placed,
                                                     Shown::Hidden));
                }
            }
            entry.replaced_items.push_back(std::move(levels));
        }
    }
}

void Level::frame_parts(KeptSet& set, ItemRun run, const ModelMesh& mesh,
                        std::int64_t time) {
    int id = run.first;
    for (const ModelMesh::Part& part : mesh.parts()) {
        set.frame(id++, part.texture ? part.texture->frame_at(time) : 0);
    }
}

void Level::draw_replacements() {
    // Each copy at its own level of detail, kept between frames (the
    // hysteresis): its level shown, the one before hidden.
    using retroeng::render::Shown;
    for (Replacement& replacement : replacements_) {
        for (std::size_t i = 0; i < replacement.placements.size(); ++i) {
            const Mat4& world = replacement.placements[i];
            int& level = replacement.levels[i];
            const int was = level;
            level = replacement.mesh.pick(level, lod_view_, world);
            if (level == was) {
                continue;
            }

            const std::vector<ItemRun>& levels = replacement.items[i];
            if (was >= 0) {
                enhanced_set_.show(levels[static_cast<std::size_t>(was)],
                                   Shown::Hidden);
            }
            enhanced_set_.show(levels[static_cast<std::size_t>(level)],
                               Shown::Visible);
        }
    }
}

void Level::draw_movers(const LevelFrame& frame, std::int64_t time) {
    using retroeng::render::Shown;
    for (std::size_t d = 0; d < dynamic_.size(); ++d) {
        Dynamic& entry = dynamic_[d];
        const EntityPose& pose =
            d < frame.poses.size() ? frame.poses[d] : EntityPose::rest();

        // A mover that kept its pose draws as a static caster (the lamps'
        // still maps keep it).
        entry.rest_frames = same_pose(pose, entry.last_pose)
                                ? std::min(entry.rest_frames + 1, rest_frames)
                                : 0;
        entry.last_pose = pose;
        const std::vector<std::optional<ModelMesh>>& stages =
            entry.rest_frames >= rest_frames ? entry.at_rest : entry.stages;

        // The run drawn now (none: nothing), its stage's casters and frames.
        ItemRun want;
        if (pose.visible && !stages.empty()) {
            const int stage = std::clamp(
                pose.stage, 0, static_cast<int>(stages.size()) - 1);
            if (const std::optional<ItemRun> replaced =
                    replaced_stage(entry, stage, pose.delta)) {
                want = *replaced;
            } else if (stages[static_cast<std::size_t>(stage)]) {
                want = entry.stage_items[static_cast<std::size_t>(stage)];
                movers_set_.place(want, pose.delta);
                const ModelMesh& mesh = *stages[static_cast<std::size_t>(stage)];
                int id = want.first;
                for (const ModelMesh::Part& part : mesh.parts()) {
                    movers_set_.caster(id, part.material.caster);
                    movers_set_.frame(
                        id++, part.texture ? part.texture->frame_at(time) : 0);
                }
            }
        }

        if (want != entry.showing) {
            movers_set_.show(entry.showing, Shown::Hidden);
            movers_set_.show(want, Shown::Visible);
            entry.showing = want;
        }
    }

    movers_set_.draw();
}

std::optional<ItemRun> Level::replaced_stage(Dynamic& entry, int stage,
                                             const Mat4& delta) {
    if (!enhanced_) {
        return std::nullopt;
    }
    const auto found = dynamic_replacements_.find(entry.offset);
    if (found == dynamic_replacements_.end() ||
        found->second.stages.empty()) {
        return std::nullopt;
    }

    const int clamped =
        std::clamp(stage, 0, static_cast<int>(found->second.stages.size()) - 1);
    const std::optional<mods::LodMesh>& mesh =
        found->second.stages[static_cast<std::size_t>(clamped)];
    if (!mesh) {
        return std::nullopt;
    }

    const Mat4 world = found->second.placed * delta;
    int& level = found->second.levels[static_cast<std::size_t>(clamped)];
    level = mesh->pick(level, lod_view_, world);
    const ItemRun run =
        entry.replaced_items[static_cast<std::size_t>(clamped)]
                            [static_cast<std::size_t>(level)];
    movers_set_.place(run, world);
    return run;
}

bool Level::draw_sprite_models(SpriteGroup& group, const LevelFrame& frame,
                               std::int64_t now) {
    const std::shared_ptr<const SpriteModel> model = SpriteModels::drawn(
        group.index, enhanced_ ? Look::Enhanced : Look::Original);
    if (!model) {
        return false;
    }

    if (!sprite_models_) {
        sprite_models_ = std::make_unique<SpriteModelView>(
            *renderer_, palette_, kept_);
    }
    for (const BlockSprite& sprite : group.sprites) {
        if (frame.hidden.find(sprite.offset) != frame.hidden.end()) {
            continue;
        }
        // Indoors the model stands on the floor under its record (SpriteFloor;
        // the billboard is centred on the record), else on its picture's foot.
        std::optional<float> floor_y;
        if (!outdoor_ && floors_ != nullptr) {
            auto found = sprite_feet_.find(sprite.offset);
            if (found == sprite_feet_.end()) {
                const float y =
                    collision::SpriteFloor::below(*floors_, sprite.centre)
                        .value_or(sprite.centre.y - sprite.size.y / 2.0f);
                found = sprite_feet_.emplace(sprite.offset, y).first;
            }
            floor_y = found->second;
        }
        const auto shift = frame.shifts.find(sprite.offset);
        const Vec3 foot = model_foot(
            sprite.centre, sprite.size,
            shift != frame.shifts.end() ? shift->second : Vec3{}, floor_y);
        sprite_models_->draw(*model, foot, sprite.size.y,
                             static_cast<float>(now) / 1000.0f,
                             sprite.offset, lod_view_);
    }

    return true;
}

Vec3 Level::model_foot(const Vec3& centre, const Vec2& size, const Vec3& shift,
                       std::optional<float> floor_y) {
    return Vec3{centre.x, floor_y.value_or(centre.y - size.y / 2.0f),
                centre.z} +
           shift;
}

void Level::draw_water(const LevelFrame& frame) {
    renderer_->set_plane_remap(std::nullopt);
    renderer_->set_plane_grade(std::nullopt);
    if (!water_ || !frame.water_pass || !frame.water_surface) {
        return;
    }

    const Plane plane{Vec3{0.0f, 1.0f, 0.0f}, -*frame.water_surface};
    const int step = static_cast<int>(frame.clock_ms * water_shimmer_steps / 1000);
    if (renderer_->lighting()) {
        renderer_->set_plane_grade(
            water_grade(water_look_->surface, *frame.water_surface, step,
                        renderer_->target().height));
    } else if (!water_table_.is_none()) {
        PlaneRemap remap;
        remap.plane = plane;
        remap.table = water_table_;
        remap.shimmer_lines = water_shimmer_lines;
        remap.step = step;
        renderer_->set_plane_remap(remap);
    }
}

PlaneGrade Level::water_grade(const Vec4& look, float surface, int step,
                              int frame_lines) {
    // c' = (1 - alpha)*c + alpha*C: the blend form of the fit.
    const Vec3 colour{look.x, look.y, look.z};
    PlaneGrade grade;
    grade.plane = Plane{Vec3{0.0f, 1.0f, 0.0f}, -surface};
    grade.scale = Vec3{1.0f - look.w, 1.0f - look.w, 1.0f - look.w};
    grade.offset = colour * look.w;
    // The shimmer in frame pixels: DOS's 200 lines read 7 px aside at 1440
    // and drag walls into the water in blocks; 4 px keeps a visible ripple
    // with a fine jagged fringe.
    grade.shimmer_lines =
        std::max(water_shimmer_lines, frame_lines / water_ripple_px);
    grade.step = step;
    return grade;
}

void Level::draw_underwater() {
    if (!water_) {
        return;
    }
    renderer_->fill_rect(
        retroeng::render::RectF{0.0f, 0.0f, renderer_->canvas_width(),
                                retroeng::render::Renderer::canvas_height},
        water_look_->underwater);
}

std::vector<Material> Level::materials() const {
    std::vector<Material> result;
    if (ground_) {
        result.push_back(ground_->material());
    }
    if (world_) {
        for (const ModelMesh::Part& part : world_->parts()) {
            result.push_back(part.material);
        }
    }
    if (world_enhanced_) {
        for (const ModelMesh::Part& part : world_enhanced_->parts()) {
            result.push_back(part.material);
        }
    }
    if (sky_) {
        for (const ModelMesh::Part& part : sky_->parts()) {
            result.push_back(part.material);
        }
    }
    for (const Dynamic& entry : dynamic_) {
        for (const auto& stage : entry.stages) {
            if (!stage) {
                continue;
            }
            for (const ModelMesh::Part& part : stage->parts()) {
                result.push_back(part.material);
            }
        }
    }
    for (const Replacement& replacement : replacements_) {
        for (const ModelMesh& mesh : replacement.mesh.all()) {
            for (const ModelMesh::Part& part : mesh.parts()) {
                result.push_back(part.material);
            }
        }
    }
    for (const auto& [offset, replacement] : dynamic_replacements_) {
        (void)offset;
        for (const auto& stage : replacement.stages) {
            if (!stage) {
                continue;
            }
            for (const ModelMesh& mesh : stage->all()) {
                for (const ModelMesh::Part& part : mesh.parts()) {
                    result.push_back(part.material);
                }
            }
        }
    }
    for (const SpriteGroup& group : sprites_) {
        result.push_back(group.material);
    }
    if (sprite_models_) {
        for (const Material& material : sprite_models_->materials()) {
            result.push_back(material);
        }
    }
    if (!stars_.is_none()) {
        result.push_back(star_material_);
    }
    if (!moon_.is_none()) {
        result.push_back(moon_material_);
    }
    if (!dusk_sky_.is_none()) {
        result.push_back(dusk_sky_material_);
    }
    if (!night_moon_.is_none()) {
        result.push_back(night_added_);
        result.push_back(night_star_material_);
        result.push_back(night_moon_material_);
    }
    return result;
}

// ---- Baked buckets ----------------------------------------------------------

std::vector<MeshChunk> Level::chunks_of(const BlockBucket& bucket) {
    std::vector<MeshChunk> chunks;
    chunks.reserve(bucket.pieces.size());
    for (const auto& piece : bucket.pieces) {
        chunks.push_back(
            MeshChunk{piece.first, piece.count, Bounds{piece.min, piece.max}});
    }
    return chunks;
}

std::vector<BlockBucket> Level::merge(
    const std::vector<BlockBucket>& world,
    const std::vector<BlockBucket>& robots) {
    std::map<baking::BlockKey, std::size_t> by_key;
    for (std::size_t i = 0; i < robots.size(); ++i) {
        by_key.emplace(robots[i].key, i);
    }

    std::vector<bool> used(robots.size(), false);
    std::vector<BlockBucket> result;
    result.reserve(world.size() + robots.size());
    for (const BlockBucket& w : world) {
        const auto found = by_key.find(w.key);
        if (found == by_key.end()) {
            result.push_back(w);
            continue;
        }

        const std::size_t index = found->second;
        used[index] = true;
        const BlockBucket& r = robots[index];
        BlockBucket merged = w;
        const auto at = static_cast<std::uint32_t>(w.vertices.size());
        const int after = static_cast<int>(w.indices.size());
        merged.vertices.insert(merged.vertices.end(), r.vertices.begin(),
                               r.vertices.end());
        merged.indices.reserve(merged.indices.size() + r.indices.size());
        for (std::uint32_t index_in_r : r.indices) {
            merged.indices.push_back(at + index_in_r);
        }
        for (const auto& piece : r.pieces) {
            merged.pieces.push_back(baking::BlockPiece{
                piece.cell_x, piece.cell_z, piece.first + after, piece.count,
                piece.min, piece.max});
        }
        result.push_back(std::move(merged));
    }

    for (std::size_t i = 0; i < robots.size(); ++i) {
        if (!used[i]) {
            result.push_back(robots[i]);
        }
    }
    return result;
}

}  // namespace skynet
