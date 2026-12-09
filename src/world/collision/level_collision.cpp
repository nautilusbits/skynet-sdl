#include "world/collision/level_collision.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string_view>

#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/wld_terrain.h"
#include "world/baking/map_block.h"

namespace skynet {
namespace {

using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::HeightField;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

Vec3 from_formats(const formats::Vec3f& value) {
    return Vec3{value.x, value.y, value.z};
}

}  // namespace

HeightField LevelCollision::ground(const formats::WldTerrain& wld) {
    return HeightField(wld.height_grid(), formats::WldTerrain::grid_w,
                       formats::WldTerrain::grid_h,
                       static_cast<float>(formats::WldTerrain::world_per_cell),
                       retroeng::Vec2{
                           0.0f,
                           -static_cast<float>(
                               formats::WldTerrain::z_flip_k)});
}

std::optional<LevelCollisionLoad> LevelCollision::load(
    const formats::GameData& data, int number) {
    auto map = data.load_map(number);
    if (!map) {
        return std::nullopt;
    }

    std::optional<formats::WldTerrain> wld;
    if (map->is_outdoor()) {
        // Borrowed ground for a map without a WLD of its own (FS MAP.029...).
        if (auto fit = data.load_wld_for(number)) {
            wld = std::move(fit->first);
        }
    }

    LevelCollisionWorld collision =
        build(data, *map, wld ? &*wld : nullptr);
    return LevelCollisionLoad{std::move(*map), std::move(wld),
                              std::move(collision)};
}

LevelCollisionWorld LevelCollision::from_block(
    const baking::MapBlock& block, const formats::MapFile& map,
    const formats::WldTerrain* wld,
    const std::function<bool(const formats::MapEntity&)>& skip) {
    LevelCollisionWorld out;
    out.world = std::make_unique<CollisionWorld>();
    if (wld != nullptr) {
        out.ground = std::make_unique<HeightField>(ground(*wld));
        out.world->add(*out.ground);
    }

    const std::function<bool(int)> skipped = [&map, &skip](int offset) {
        if (!skip) {
            return false;
        }
        const formats::MapEntity* entity = map.try_get_entity_at(offset);
        return entity != nullptr && skip(*entity);
    };

    int meshes = 0;
    for (const baking::BlockCollider& collider : block.colliders) {
        if (!skipped(collider.offset)) {
            ++meshes;
        }
    }

    out.grid = std::make_unique<TriangleGrid>(block.triangles(skipped),
                                              grid_cell);
    if (out.grid->count() > 0) {
        out.world->add(*out.grid);
    } else {
        out.grid.reset();
    }

    out.stats.meshes = meshes;
    out.stats.triangles = out.grid ? out.grid->count() : 0;
    out.stats.missing = block.collision_missing;
    return out;
}

LevelCollisionWorld LevelCollision::build(
    const formats::GameData& data, const formats::MapFile& map,
    const formats::WldTerrain* wld,
    const std::function<bool(const formats::MapEntity&)>& skip) {
    LevelCollisionWorld out;
    out.world = std::make_unique<CollisionWorld>();
    if (wld != nullptr) {
        out.ground = std::make_unique<HeightField>(ground(*wld));
        out.world->add(*out.ground);
    }

    struct ModelEntry {
        std::string name;
        std::optional<std::vector<std::array<Vec3, 3>>> faces;
    };
    std::vector<Triangle> triangles;
    int meshes = 0;
    std::map<std::string, ModelEntry> models;
    std::unique_ptr<formats::BsaArchive> objects;
    std::unique_ptr<formats::BsaArchive> enemies;
    if (data.exists("MDMDOBJS.BSA")) {
        objects = data.open_archive("MDMDOBJS.BSA");
    }
    if (data.exists("MDMDENMS.BSA")) {
        enemies = data.open_archive("MDMDENMS.BSA");
    }

    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() != formats::MapEntityVariant::Mesh ||
            entity.name_index < 0 ||
            entity.name_index >= static_cast<int>(map.names().size()) ||
            (skip && skip(entity))) {
            continue;
        }

        const std::string& name =
            map.names()[static_cast<std::size_t>(entity.name_index)];
        if (name.empty()) {
            continue;
        }

        const std::string key = lower_ascii(name);
        auto found = models.find(key);
        if (found == models.end()) {
            const std::string file = name + ".3D";
            std::optional<std::vector<std::uint8_t>> bytes;
            if (objects) {
                bytes = objects->read(file);
            }
            if (!bytes || bytes->empty()) {
                bytes.reset();
                if (enemies) {
                    bytes = enemies->read(file);
                }
            }

            ModelEntry entry;
            entry.name = name;
            if (bytes && !bytes->empty()) {
                if (auto model = formats::Model3D::parse(*bytes)) {
                    entry.faces = faces(*model);
                }
            }
            found = models.emplace(key, std::move(entry)).first;
        }

        if (!found->second.faces) {
            continue;
        }

        ++meshes;
        // The placement Level::build_models draws with (DOS FUN_0014e100 in
        // Y-up axes).
        const retroeng::Mat4 placed = placement(entity);
        for (const auto& triangle : *found->second.faces) {
            triangles.push_back(Triangle{
                placed.transform_point(triangle[0]),
                placed.transform_point(triangle[1]),
                placed.transform_point(triangle[2]), entity.file_offset});
        }
    }
    objects.reset();
    enemies.reset();

    auto grid = std::make_unique<TriangleGrid>(std::move(triangles), grid_cell);
    if (grid->count() > 0) {
        out.stats.triangles = grid->count();
        out.world->add(*grid);
        out.grid = std::move(grid);
    }

    out.stats.meshes = meshes;
    for (const auto& item : models) {
        if (!item.second.faces) {
            out.stats.missing.push_back(item.second.name + ".3D");
        }
    }
    std::sort(out.stats.missing.begin(), out.stats.missing.end());
    return out;
}

retroeng::Mat4 LevelCollision::placement(
    const formats::MapEntity& entity) {
    return retroeng::Mat4::create_rotation_y(
               static_cast<float>(entity.yaw_radians())) *
           retroeng::Mat4::create_rotation_x(
               static_cast<float>(entity.pitch_radians())) *
           retroeng::Mat4::create_rotation_z(
               static_cast<float>(-entity.roll_radians())) *
           retroeng::Mat4::create_translation(
               Vec3{static_cast<float>(entity.x),
                    static_cast<float>(-entity.y),
                    static_cast<float>(-entity.z)});
}

std::vector<std::array<Vec3, 3>> LevelCollision::faces(
    const formats::Model3D& model) {
    std::vector<std::array<Vec3, 3>> list;
    for (const formats::ModelFace& face : model.faces()) {
        for (const std::array<int, 3>& corner :
             formats::Model3D::triangle_fan(face)) {
            list.push_back(
                {from_formats(formats::Model3D::to_y_up(
                     model.vertices()
                         [static_cast<std::size_t>(face.indices[corner[0]])])),
                 from_formats(formats::Model3D::to_y_up(
                     model.vertices()
                         [static_cast<std::size_t>(face.indices[corner[1]])])),
                 from_formats(formats::Model3D::to_y_up(
                     model.vertices()
                         [static_cast<std::size_t>(face.indices[corner[2]])]))});
        }
    }
    return list;
}

}  // namespace skynet
