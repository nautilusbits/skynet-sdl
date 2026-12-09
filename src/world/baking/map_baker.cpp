#include "world/baking/map_baker.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/vertex.h"
#include "data/game_tables.h"
#include "formats/bsa.h"
#include "formats/map_file.h"
#include "formats/md5.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/transfrm_prs.h"
#include "formats/wld_terrain.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "world/baking/mover_faces.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "world/collision/level_collision.h"
#include "world/lights/emissive_lamps.h"
#include "world/lights/level_lights.h"
#include "world/lights/indoor_shading.h"
#include "assets/model_mesh.h"
#include "world/sprite_rules.h"
#include "assets/static_batch.h"
#include "world/terrain.h"
#include "assets/texture_store.h"

namespace skynet::baking {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Vertex;
using skynet::formats::ByteSpan;
using skynet::formats::BsaArchive;
using skynet::formats::GameData;
using skynet::formats::HazeTable;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::formats::Palette;
using skynet::formats::TransfrmPrs;
using skynet::formats::WldTerrain;
using skynet::IndoorShading;
using skynet::LevelCollision;
using skynet::behaviour::BehaviourModel;
using skynet::ModelMesh;
using skynet::ModelSurface;
using skynet::SpriteRules;
using skynet::StaticBatch;
using skynet::SurfaceKey;
using skynet::Terrain;

namespace {

/// A name lower-cased for the case-insensitive model caches.
std::string key_of_name(const std::string& name) {
    std::string key = name;
    for (char& c : key) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return key;
}

std::string numbered(const char* format, int number) {
    char text[32];
    std::snprintf(text, sizeof(text), format, number);
    return text;
}

/// Placed surfaces per surface key and per map cell; flattened cell by cell
/// (row-major), so each cell's part of a key is one index range.
class CellBatch {
public:
    void add(const std::vector<ModelSurface>& surfaces, const Mat4& world,
             const StaticBatch::ShadeFn& shade,
             const std::pair<int, int>& cell) {
        for (const ModelSurface& surface : surfaces) {
            auto found = buckets_.find(surface.key);
            if (found == buckets_.end()) {
                found = buckets_.emplace(surface.key, Cells{}).first;
                order_.push_back(surface.key);
            }

            // Keyed (z, x): row-major, as the C# SortedDictionary<(Z, X)>.
            Part& part = found->second[{cell.second, cell.first}];
            const std::size_t at = part.vertices.size();
            StaticBatch::place(surface, world, shade, part.vertices,
                               part.indices);

            // Whole units: neighbours that miss by a fraction (FS sewers:
            // 59.12 against 59) meet (#55). nearbyint rounds half to even, as
            // C#'s Vector3.Round.
            for (std::size_t i = at; i < part.vertices.size(); ++i) {
                Vec3& p = part.vertices[i].position;
                p = Vec3{std::nearbyint(p.x), std::nearbyint(p.y),
                         std::nearbyint(p.z)};
            }
        }
    }

    std::vector<BlockBucket> to_buckets(TextureStore& textures) const {
        std::vector<BlockBucket> result;
        for (const SurfaceKey& key : order_) {
            auto found = buckets_.find(key);
            if (found == buckets_.end()) {
                continue;
            }

            BlockBucket bucket;
            bucket.key = block_key(textures, key);
            for (const auto& [cell, part] : found->second) {
                const int first = static_cast<int>(bucket.indices.size());
                const auto at = static_cast<std::uint32_t>(bucket.vertices.size());
                Vec3 min{std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max()};
                Vec3 max{std::numeric_limits<float>::lowest(),
                         std::numeric_limits<float>::lowest(),
                         std::numeric_limits<float>::lowest()};
                for (const Vertex& vertex : part.vertices) {
                    min.x = std::min(min.x, vertex.position.x);
                    min.y = std::min(min.y, vertex.position.y);
                    min.z = std::min(min.z, vertex.position.z);
                    max.x = std::max(max.x, vertex.position.x);
                    max.y = std::max(max.y, vertex.position.y);
                    max.z = std::max(max.z, vertex.position.z);
                }

                bucket.vertices.insert(bucket.vertices.end(),
                                       part.vertices.begin(),
                                       part.vertices.end());
                for (std::uint32_t index : part.indices) {
                    bucket.indices.push_back(at + index);
                }

                bucket.pieces.push_back(BlockPiece{cell.second, cell.first,
                                                   first,
                                                   static_cast<int>(
                                                       bucket.indices.size()) -
                                                       first,
                                                   min, max});
            }

            result.push_back(std::move(bucket));
        }
        return result;
    }

private:
    struct Part {
        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
    };

    using Cells = std::map<std::pair<int, int>, Part>;

    static BlockKey block_key(TextureStore& textures, const SurfaceKey& key) {
        BlockKey out;
        out.flat = key.flat_index;
        if (!key.texture.is_none()) {
            out.texture = textures.ref_of(key.texture);
        }
        return out;
    }

    std::map<SurfaceKey, Cells> buckets_;
    std::vector<SurfaceKey> order_;
};

/// The steps a slide's travel is checked in for faces on a wall's plane
/// (travel_of).
constexpr int path_steps = 4;

/// The offsets a dynamic mesh passes, for MoverFaces: a slide's or jump's
/// travel in path_steps steps (DOS axes X, Y down, Z -> +X, -Y, -Z, as
/// LevelBehaviour moves it), else its rest pose alone.
std::vector<Vec3> travel_of(const MapEntity& e) {
    using behaviour::ActRules;
    using behaviour::MoverFamily;
    const std::optional<behaviour::MoverParams> m =
        ActRules::is_mover(e.act_type) ? ActRules::mover(e.act_type)
                                       : std::nullopt;
    if (!m || (m->family != MoverFamily::Slide &&
               m->family != MoverFamily::Slide5F &&
               m->family != MoverFamily::Jump)) {
        return {Vec3{}};
    }

    // 0x1385a0 drops a 0x5F slide straight down the level's Y.
    const int axis = m->family == MoverFamily::Slide5F ? 1 : m->axis;
    const Vec3 unit = axis == 1   ? Vec3{0.0f, -1.0f, 0.0f}
                      : axis == 2 ? Vec3{0.0f, 0.0f, -1.0f}
                                  : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 way = unit * (m->span * m->sign);
    std::vector<Vec3> path;
    for (int i = 0; i <= path_steps; ++i) {
        path.push_back(way * static_cast<float>(i) /
                       static_cast<float>(path_steps));
    }
    return path;
}

/// The collision world of the baked meshes alone (no ground), as the level
/// collides with them, into `world`; `grid` keeps the triangles it points at.
void mesh_world(const std::vector<BlockCollider>& colliders,
                std::unique_ptr<retroeng::physics::TriangleGrid>& grid,
                retroeng::physics::CollisionWorld& world) {
    std::vector<retroeng::physics::Triangle> triangles;
    for (const BlockCollider& c : colliders) {
        for (std::size_t i = 0; i + 2 < c.corners.size(); i += 3) {
            triangles.push_back(retroeng::physics::Triangle{
                c.corners[i], c.corners[i + 1], c.corners[i + 2], c.offset});
        }
    }

    if (triangles.empty()) {
        return;
    }
    grid = std::make_unique<retroeng::physics::TriangleGrid>(
        std::move(triangles), LevelCollision::grid_cell);
    world.add(*grid);
}

std::pair<int, int> cell_of(float x, float z) {
    return {static_cast<int>(std::floor(x / MapBaker::cell_size)),
            static_cast<int>(std::floor(z / MapBaker::cell_size))};
}

/// The robots of the enemy-start markers (type 2) in their rest pose, as
/// Level::build_models places them: at the marker (Y + enemy_lift).
int bake_robots(
    const MapFile& map, CellBatch& batch, const StaticBatch::ShadeFn& shade,
    const std::function<const std::vector<ModelSurface>*(const std::string&,
                                                        bool)>& load,
    BakeInputs& inputs) {
    bool has_markers = false;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Sprite && e.marker_type == 2) {
            has_markers = true;
            break;
        }
    }
    if (!has_markers) {
        return 0;
    }

    const std::vector<formats::EnemyType> types = inputs.enemy_types();
    int count = 0;

    std::function<void(int, const Mat4&, int, std::pair<int, int>)> place =
        [&](int type, const Mat4& world, int depth,
            std::pair<int, int> cell) {
            if (type < 0 || type >= static_cast<int>(types.size()) ||
                depth > MapBaker::max_segment_depth) {
                return;
            }

            const formats::EnemyType& t = types[static_cast<std::size_t>(type)];
            if (!t.model_file.empty()) {
                if (const auto* s = load(t.model_file, true)) {
                    batch.add(*s, world, shade, cell);
                }
            }

            for (const formats::EnemySegment& seg : t.segments) {
                const Vec3 euler{static_cast<float>(seg.pitch & 0x7FF),
                                 static_cast<float>(seg.yaw & 0x7FF),
                                 static_cast<float>(seg.roll & 0x7FF)};
                const Vec3 at{static_cast<float>(seg.x),
                              static_cast<float>(-seg.y),
                              static_cast<float>(-seg.z)};
                const Mat4 local = BehaviourModel::placement(euler, at);
                place(seg.child_type, local * world, depth + 1, cell);
            }
        };

    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Sprite && e.marker_type == 2 &&
            e.enemy_type >= 0) {
            const Mat4 at = Mat4::create_translation(
                Vec3{static_cast<float>(e.x),
                     -static_cast<float>(e.y + MapBaker::enemy_lift),
                     static_cast<float>(-e.z)});
            place(e.enemy_type, at, 0, cell_of(static_cast<float>(e.x),
                                               static_cast<float>(-e.z)));
            ++count;
        }
    }

    return count;
}

}  // namespace

}  // namespace skynet::baking

// ---- The bake ---------------------------------------------------------------

namespace skynet::baking {

std::string MapBaker::path_of(int number) {
    return "maps/MAP." + numbered("%03d", number) + ".block";
}

std::vector<int> MapBaker::map_numbers(const GameData& data) {
    std::set<int> numbers;
    const std::unique_ptr<BsaArchive> archive = data.open_map_archive();
    if (archive) {
        for (const skynet::formats::BsaEntry& entry : archive->entries()) {
            const std::string& name = entry.name;
            if (name.size() != 7 || key_of_name(name).compare(0, 4, "map.") != 0) {
                continue;
            }

            bool digits = true;
            int value = 0;
            for (std::size_t i = 4; i < name.size(); ++i) {
                if (name[i] < '0' || name[i] > '9') {
                    digits = false;
                    break;
                }
                value = value * 10 + (name[i] - '0');
            }
            if (digits) {
                numbers.insert(value);
            }
        }
    }
    return std::vector<int>(numbers.begin(), numbers.end());
}

std::string MapBaker::source_hash_of(const std::vector<BlockInput>& inputs) {
    std::vector<const BlockInput*> sorted;
    sorted.reserve(inputs.size());
    for (const BlockInput& input : inputs) {
        sorted.push_back(&input);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const BlockInput* a, const BlockInput* b) {
                  return a->name < b->name;
              });

    std::string text;
    for (const BlockInput* input : sorted) {
        text += input->name;
        text += '=';
        text += input->md5;
        text += '\n';
    }

    const std::string md5 = skynet::formats::md5_hex(ByteSpan{
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    return "mapblock " + std::to_string(MapBlock::format_version) + " tool " +
           tool_version + " md5 " + md5;
}

std::string MapBaker::current_source_hash(
    BakeInputs& inputs, const std::vector<BlockInput>& stored) {
    std::vector<BlockInput> now;
    now.reserve(stored.size());
    for (const BlockInput& input : stored) {
        now.push_back(BlockInput{input.name, inputs.md5_of(input.name)});
    }
    return source_hash_of(now);
}

std::optional<MapBlock> MapBaker::bake(const GameData& data, int number,
                                       const MapFile* edited,
                                       const BakeTables* tables) {
    BakeInputs inputs(data, tables != nullptr ? *tables : BakeTables::current());

    // The map's own bytes are read (and hashed) even for an editor's in-memory
    // map, so the block records the input; a data folder without the map can
    // still bake one it was handed.
    const std::string map_name = numbered("MAP.%03d", number);
    const std::optional<std::vector<std::uint8_t>> map_bytes =
        inputs.read(map_name);
    std::optional<MapFile> parsed;
    if (map_bytes) {
        parsed = MapFile::parse(ByteSpan{*map_bytes});
    }
    if (!parsed && edited == nullptr) {
        return std::nullopt;
    }
    const MapFile map =
        edited != nullptr ? *edited : inputs.with_layer(number, *parsed);

    std::optional<Palette> palette;
    if (const std::optional<std::vector<std::uint8_t>> bytes =
            inputs.read(BakeInputs::palette)) {
        palette = Palette::parse(ByteSpan{*bytes});
    }
    if (!palette) {
        throw std::runtime_error(
            "No game palette (SKYNET.COL) in the data folder.");
    }

    std::optional<HazeTable> haze;
    if (const std::optional<std::vector<std::uint8_t>> bytes =
            inputs.read("HAZE.000")) {
        haze = HazeTable::parse(ByteSpan{*bytes});
    }
    TransfrmPrs transfrm = TransfrmPrs::parse(ByteSpan{});
    if (const std::optional<std::vector<std::uint8_t>> bytes =
            inputs.read(BakeInputs::transfrm)) {
        transfrm = TransfrmPrs::parse(ByteSpan{*bytes});
    }
    TextureStore textures(nullptr, data);

    MapBlock block;
    block.number = number;
    block.outdoor = map.is_outdoor();
    const bool outdoor = block.outdoor;

    std::vector<std::string> missing;
    std::optional<WldTerrain> wld;
    TerrainCells cells;
    std::optional<TerrainGeometry> terrains;
    if (outdoor) {
        // No WLD of its own (Future Shock's MAP.001, 003, 029, 040, 080, 114,
        // 171): the best fit's, as the game loads.
        std::string wld_name = numbered("WLD.%03d", number);
        if (!inputs.read(wld_name)) {
            if (const auto fit = data.load_wld_for(number)) {
                wld_name = "WLD." + fit->second;
            }
        }
        if (const std::optional<std::vector<std::uint8_t>> wld_bytes =
                inputs.read(wld_name)) {
            wld = WldTerrain::parse(ByteSpan{*wld_bytes});
        }
        if (wld) {
            // The whole field, shared by every map on this WLD; the block
            // keeps its crop.
            cells = terrain_crop(map);
            const AtlasLayout layout =
                Terrain::layout(textures.bank(Terrain::tile_bank));
            const std::string tiles_name =
                numbered("TEXTURE.%03d", Terrain::tile_bank);
            const std::string wld_md5 = inputs.md5_of(wld_name);
            const std::string tiles_md5 = inputs.md5_of(tiles_name);
            const auto build = [&] {
                return MapGround::build(*wld, layout, wld_md5, tiles_md5);
            };
            // A bake of many maps builds each WLD's field once.
            const std::shared_ptr<BakeMemo>& memo = inputs.tables().memo;
            MapGround ground =
                memo ? *memo->ground(wld_md5 + " " + tiles_md5, build)
                     : build();
            terrains = ground.crop(cells);
            block.ground = std::move(ground);
        } else {
            missing.push_back(wld_name);
        }
    }

    std::unique_ptr<IndoorShading> shading;
    StaticBatch::ShadeFn shade;
    if (!outdoor && haze) {
        shading = std::make_unique<IndoorShading>(map, *haze, *palette);
        IndoorShading* model = shading.get();
        shade = [model](const Vec3& position, const Vec3& normal) {
            return model->vertex_shade(position, normal);
        };
    }

    // The models: props (objects first), robots (enemies first), cached apart
    // as Level does.
    std::map<std::string, std::optional<std::vector<ModelSurface>>> surfaces;
    std::map<std::string, std::optional<std::vector<ModelSurface>>>
        robot_surfaces;
    std::vector<std::string> robot_missing;
    bool loading_robots = false;

    auto load = [&](const std::string& file,
                    bool enemy_first) -> const std::vector<ModelSurface>* {
        auto& cache = enemy_first ? robot_surfaces : surfaces;
        const std::string key = key_of_name(file);
        auto found = cache.find(key);
        if (found != cache.end()) {
            return found->second ? &*found->second : nullptr;
        }

        std::optional<std::vector<ModelSurface>> list;
        const std::optional<std::vector<std::uint8_t>> bytes = inputs.read(
            (enemy_first ? BakeInputs::robot_prefix : BakeInputs::model_prefix) +
            file);
        if (bytes && !bytes->empty()) {
            if (std::optional<Model3D> model = Model3D::parse(ByteSpan{*bytes})) {
                std::vector<ModelSurface> built =
                    ModelMesh::surfaces(*model, textures, 0, enemy_first);
                if (!built.empty()) {
                    list = std::move(built);
                }
            }
        }
        if (!list) {
            (loading_robots ? robot_missing : missing).push_back(file);
        }
        found = cache.emplace(key, std::move(list)).first;
        return found->second ? &*found->second : nullptr;
    };

    CellBatch world;
    std::vector<MoverPath> dynamic;
    int instances = 0;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Mesh || e.name_index < 0 ||
            e.name_index >= static_cast<int>(map.names().size())) {
            continue;
        }

        const std::string& name = map.names()[static_cast<std::size_t>(
            e.name_index)];
        if (name.empty()) {
            continue;
        }

        const std::vector<ModelSurface>* surface = load(name + ".3D", false);
        if (surface == nullptr) {
            continue;
        }

        const Mat4 placed = BehaviourModel::placement(
            BehaviourModel::euler(e), BehaviourModel::position(e));
        ++instances;
        if (BehaviourModel::is_dynamic(map, e, transfrm)) {
            const std::vector<std::string> stage_names =
                BehaviourModel::stage_meshes(map, e, transfrm);
            std::vector<std::optional<std::vector<BlockBucket>>> stages;
            stages.reserve(stage_names.size());
            for (const std::string& stage_name : stage_names) {
                const std::vector<ModelSurface>* stage_surface =
                    load(stage_name + ".3D", false);
                if (stage_surface == nullptr) {
                    stages.push_back(std::nullopt);
                    continue;
                }

                StaticBatch one;
                one.add(*stage_surface, placed, shade);
                std::vector<BlockBucket> buckets;
                bool any = false;
                for (const StaticBatch::Bucket& b : one.buckets()) {
                    BlockBucket out;
                    out.key.flat = b.key.flat_index;
                    if (!b.key.texture.is_none()) {
                        out.key.texture = textures.ref_of(b.key.texture);
                    }
                    out.vertices = b.vertices;
                    out.indices = b.indices;
                    any = any || !out.indices.empty();
                    buckets.push_back(std::move(out));
                }
                stages.push_back(any
                                     ? std::optional<std::vector<BlockBucket>>(
                                           std::move(buckets))
                                     : std::nullopt);
            }
            dynamic.push_back(
                MoverPath{BlockDynamic{e.file_offset, std::move(stages)},
                          travel_of(e)});
            continue;
        }

        world.add(*surface, placed, shade,
                  cell_of(static_cast<float>(e.x),
                          static_cast<float>(-e.z)));
    }

    const int model_texture_count =
        static_cast<int>(textures.created().size());
    int model_count = 0;
    for (const auto& entry : surfaces) {
        if (entry.second) {
            ++model_count;
        }
    }

    loading_robots = true;
    CellBatch robots;
    const int enemy_count = bake_robots(map, robots, shade, load, inputs);
    const int robot_texture_count =
        static_cast<int>(textures.created().size());

    std::set<std::string> model_names;
    for (const auto& entry : surfaces) {
        if (entry.second) {
            model_names.insert(entry.first);
        }
    }
    for (const auto& entry : robot_surfaces) {
        if (entry.second) {
            model_names.insert(entry.first);
        }
    }
    const int model_count_with_robots =
        static_cast<int>(model_names.size());

    // Every placed variant-1 mesh's frame-0 triangles, as LevelCollision
    // places them.
    std::map<std::string, std::optional<std::vector<std::array<Vec3, 3>>>>
        collider_models;
    std::map<std::string, std::string> collider_names;
    std::vector<BlockCollider> colliders;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Mesh || e.name_index < 0 ||
            e.name_index >= static_cast<int>(map.names().size())) {
            continue;
        }

        const std::string& name = map.names()[static_cast<std::size_t>(
            e.name_index)];
        if (name.empty()) {
            continue;
        }

        auto found = collider_models.find(key_of_name(name));
        if (found == collider_models.end()) {
            std::optional<std::vector<std::array<Vec3, 3>>> faces;
            const std::optional<std::vector<std::uint8_t>> bytes = inputs.read(
                std::string(BakeInputs::model_prefix) + name + ".3D");
            if (bytes) {
                if (std::optional<Model3D> model =
                        Model3D::parse(ByteSpan{*bytes})) {
                    faces = LevelCollision::faces(*model);
                }
            }
            collider_names.emplace(key_of_name(name), name);
            found = collider_models
                        .emplace(key_of_name(name), std::move(faces))
                        .first;
        }
        if (!found->second) {
            continue;
        }

        const Mat4 placed = LevelCollision::placement(e);
        const std::vector<std::array<Vec3, 3>>& faces = *found->second;
        std::vector<Vec3> corners;
        corners.reserve(faces.size() * 3);
        for (const std::array<Vec3, 3>& face : faces) {
            corners.push_back(placed.transform_point(face[0]));
            corners.push_back(placed.transform_point(face[1]));
            corners.push_back(placed.transform_point(face[2]));
        }
        colliders.push_back(BlockCollider{e.file_offset, std::move(corners)});
    }

    std::vector<std::string> collision_missing;
    for (const auto& entry : collider_models) {
        if (!entry.second) {
            collision_missing.push_back(collider_names[entry.first] + ".3D");
        }
    }
    std::sort(collision_missing.begin(), collision_missing.end());

    // The items on roofs and beams stand on the meshes' tops.
    std::unique_ptr<retroeng::physics::TriangleGrid> mesh_grid;
    retroeng::physics::CollisionWorld meshes;
    mesh_world(colliders, mesh_grid, meshes);

    // The billboards as Level groups them: by sprite index and phase, in key
    // order.
    std::map<std::pair<int, int>, std::vector<BlockSprite>> groups;
    int sprite_count = 0;
    int pickup_count = 0;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Sprite || e.is_marker() ||
            e.marker_type != -1 || e.sprite_index < 0) {
            continue;
        }

        const std::optional<GpuTexture> texture =
            textures.get(e.sprite_bank(), e.sprite_record(), false);
        if (!texture) {
            continue;
        }

        const bool item = SpriteRules::is_item(e.sprite_index);
        const float scale = item ? SpriteRules::item_scale : SpriteRules::sprite_scale;
        const Vec2 size{static_cast<float>(texture->width) * scale,
                        static_cast<float>(texture->height) * scale};
        const float base_y = SpriteRules::foot(
            e, outdoor && wld ? &*wld : nullptr, &meshes);
        const int phase =
            texture->animated() && !item ? e.file_offset % texture->frames : 0;
        // DOS centres the picture on the record (0x136f3f mode 1 ->
        // 0x14f0dc), outdoors too: lamps hang (#45, #52). Outdoors scenery
        // never under the ground (records under the port's terrain stay on
        // it); items keep their floor (#21; the pickups' feet).
        const float record_y = static_cast<float>(-e.y);
        const float standing = base_y + size.y / 2.0f;
        const float centre_y = !outdoor ? record_y
                               : item   ? standing
                                        : std::max(record_y, standing);
        groups[{e.sprite_index, phase}].push_back(
            BlockSprite{Vec3{static_cast<float>(e.x), centre_y,
                             static_cast<float>(-e.z)},
                        size, e.file_offset});
        ++sprite_count;
        if (item) {
            ++pickup_count;
        }
    }

    std::vector<BlockSpriteGroup> sprite_groups;
    for (auto& entry : groups) {
        if (!textures.get(entry.first.first >> 7, entry.first.first & 0x7F,
                          false)) {
            continue;
        }
        sprite_groups.push_back(BlockSpriteGroup{entry.first.first,
                                                 entry.first.second,
                                                 std::move(entry.second)});
    }


    // The enhanced look's lamps: the art lamps the classifier finds, then the
    // map's fires.
    // G6: the shipped light rows are baked into the lamps: a changed row bakes
    // the map again.
    inputs.read(BakeInputs::lights_of(number));
    block.lamps = lights::EmissiveLamps::for_map(
        data, map, number, lights::LevelLights::art_lamp_max_fraction);

    const std::vector<skynet::TextureRef>& created = textures.created();
    block.mesh_instances = instances;
    block.enemy_count = enemy_count;
    block.sprite_count = sprite_count;
    block.pickup_count = pickup_count;
    block.model_count = model_count;
    block.model_count_with_robots = model_count_with_robots;
    block.missing = std::move(missing);
    block.missing_robots = std::move(robot_missing);
    block.terrain_cells = cells;
    block.terrain = std::move(terrains);
    block.model_textures.assign(
        created.begin(),
        created.begin() + model_texture_count);
    block.robot_textures.assign(
        created.begin() + model_texture_count,
        created.begin() + robot_texture_count);
    block.sprite_textures.assign(created.begin() + robot_texture_count,
                                 created.end());
    // The world first: the dynamic meshes' faces on its planes are lifted off
    // them (#72).
    block.world = world.to_buckets(textures);
    block.robots = robots.to_buckets(textures);
    block.dynamic = MoverFaces::separate(block.world, dynamic);
    block.sprites = std::move(sprite_groups);
    block.colliders = std::move(colliders);
    block.collision_missing = std::move(collision_missing);

    // Everything else read: the texture banks (the ground's tiles, the
    // models', the sprites').
    const std::vector<int> banks_read = textures.banks_read();
    std::set<int> banks(banks_read.begin(), banks_read.end());
    banks.insert(Terrain::tile_bank);
    for (int bank : banks) {
        inputs.read(numbered("TEXTURE.%03d", bank));
    }

    block.inputs = inputs.used();
    block.source_hash = source_hash_of(block.inputs);
    return block;
}

TerrainCells MapBaker::terrain_crop(const MapFile& map) {
    std::map<int, std::vector<Vec2>> by_type;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::Sprite && e.marker_type >= 30 &&
            e.marker_type <= 39) {
            by_type[e.marker_type].push_back(Vec2{
                static_cast<float>(e.x), static_cast<float>(-e.z)});
        }
    }

    std::optional<Vec2> lo;
    std::optional<Vec2> hi;
    for (const auto& entry : by_type) {
        const std::vector<Vec2>& points = entry.second;
        for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
            const Vec2 a = points[i];
            const Vec2 b = points[i + 1];
            if (!lo) {
                lo = a;
            }
            if (!hi) {
                hi = a;
            }
            lo = Vec2{std::min(lo->x, std::min(a.x, b.x)),
                      std::min(lo->y, std::min(a.y, b.y))};
            hi = Vec2{std::max(hi->x, std::max(a.x, b.x)),
                      std::max(hi->y, std::max(a.y, b.y))};
        }
    }

    if (!lo || !hi) {
        return TerrainCells{};
    }

    Vec2 minimum = *lo;
    Vec2 maximum = *hi;
    minimum.x -= terrain_view_margin;
    minimum.y -= terrain_view_margin;
    maximum.x += terrain_view_margin;
    maximum.y += terrain_view_margin;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() == MapEntityVariant::None) {
            continue;
        }
        minimum.x = std::min(
            minimum.x, static_cast<float>(e.x) - terrain_entity_pad);
        minimum.y = std::min(
            minimum.y, static_cast<float>(-e.z) - terrain_entity_pad);
        maximum.x = std::max(
            maximum.x, static_cast<float>(e.x) + terrain_entity_pad);
        maximum.y = std::max(
            maximum.y, static_cast<float>(-e.z) + terrain_entity_pad);
    }

    const double k = WldTerrain::z_flip_k;
    int c0 = static_cast<int>(std::floor(minimum.x / 256.0f));
    int r0 = static_cast<int>(std::floor((minimum.y + k) / 256.0f));
    int c1 = static_cast<int>(std::ceil(maximum.x / 256.0f));
    int r1 = static_cast<int>(std::ceil((maximum.y + k) / 256.0f));
    c0 = std::clamp(c0, 0, 255);
    r0 = std::clamp(r0, 0, 255);
    c1 = std::clamp(c1, 0, 255);
    r1 = std::clamp(r1, 0, 255);
    if (c1 <= c0 || r1 <= r0 ||
        (c0 == 0 && r0 == 0 && c1 == 255 && r1 == 255)) {
        return TerrainCells{};
    }

    return TerrainCells{c0, r0, c1 - c0, r1 - r0};
}

}  // namespace skynet::baking
