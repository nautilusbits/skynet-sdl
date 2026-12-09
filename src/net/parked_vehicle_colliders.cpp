// Port of SkyNet.Game/Net/ParkedVehicleColliders.cs.

#include "net/parked_vehicle_colliders.h"

#include <array>
#include <utility>

#include "world/collision/level_collision.h"
#include "gameplay/enemies/enemy_models.h"
#include "net/dm_frame.h"

namespace skynet::net {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::Triangle;

namespace {

/// The HK's half width and half length about its marker (its ground probes,
/// 0x51FFE).
constexpr float hk_half_width = 50.0f;
constexpr float hk_half_length = 115.0f;

/// How high the block under the HK reaches over its feet: its belly rises
/// from 46 to 135 towards the tail, so the gap left over the block (<= 55) is
/// lower than the soldier.
constexpr float hk_belly_top = 80.0f;

/// The box's six sides as quads of corner indices (bit 0 x, bit 1 y, bit 2
/// z), two triangles each.
constexpr std::array<std::array<int, 4>, 6> box_quads{{
    {0, 1, 3, 2},
    {4, 6, 7, 5},
    {0, 2, 6, 4},
    {1, 5, 7, 3},
    {0, 4, 5, 1},
    {2, 3, 7, 6},
}};

/// The HK's mesh stands on its skids with a belly the soldier walked under
/// (MAP.601): a solid box under it, +-50 x +-115 from the feet up to
/// hk_belly_top.
void add_belly(std::vector<std::array<Vec3, 3>>& faces, float foot_y) {
    const Vec3 lo{-hk_half_width, foot_y, -hk_half_length};
    const Vec3 hi{hk_half_width, foot_y + hk_belly_top, hk_half_length};
    const auto corner = [&](int i) {
        return Vec3{(i & 1) == 0 ? lo.x : hi.x, (i & 2) == 0 ? lo.y : hi.y,
                    (i & 4) == 0 ? lo.z : hi.z};
    };

    for (const std::array<int, 4>& q : box_quads) {
        faces.push_back({corner(q[0]), corner(q[1]), corner(q[2])});
        faces.push_back({corner(q[0]), corner(q[2]), corner(q[3])});
    }
}

}  // namespace

ParkedVehicleColliders::ParkedVehicleColliders(VehiclesFn vehicles,
                                               enemies::EnemyModels& models)
    : vehicles_(std::move(vehicles)), models_(models) {}

Box ParkedVehicleColliders::bounds() const {
    Box box = Box::empty();
    for (const DmVehicle& v : vehicles_()) {
        const Placed* p = place(v);
        if (p != nullptr) {
            box = box.union_with(p->bounds);
        }
    }
    return box;
}

void ParkedVehicleColliders::gather(const Box& box,
                                    std::vector<Triangle>& into) const {
    for (const DmVehicle& v : vehicles_()) {
        const Placed* p = place(v);
        if (p == nullptr || !p->bounds.overlaps(box)) {
            continue;
        }

        for (const Triangle& t : p->triangles) {
            if (Box{t.min(), t.max()}.overlaps(box)) {
                into.push_back(t);
            }
        }
    }
}

const ParkedVehicleColliders::Placed* ParkedVehicleColliders::place(
    const DmVehicle& v) const {
    if (v.driver != 0 || v.wrecked || shape(v.kind) == nullptr) {
        return nullptr;
    }

    auto found = placed_.find(v.key);
    if (found != placed_.end() && found->second.at == v.position &&
        found->second.yaw == v.yaw) {
        return &found->second;
    }

    const Shape& s = *shape(v.kind);
    const Mat4 world =
        Mat4::create_translation(Vec3{0.0f, -s.foot_y, 0.0f}) *
        Mat4::create_rotation_y(v.yaw) *
        Mat4::create_translation(v.position);

    Placed placed;
    placed.at = v.position;
    placed.yaw = v.yaw;
    placed.triangles.reserve(s.faces.size());
    for (const std::array<Vec3, 3>& f : s.faces) {
        Triangle t;
        t.a = world.transform_point(f[0]);
        t.b = world.transform_point(f[1]);
        t.c = world.transform_point(f[2]);
        placed.bounds = placed.bounds.include(t.a).include(t.b).include(t.c);
        placed.triangles.push_back(t);
    }

    return &placed_.insert_or_assign(v.key, std::move(placed)).first->second;
}

const ParkedVehicleColliders::Shape* ParkedVehicleColliders::shape(
    missions::VehicleMode kind) const {
    auto found = shapes_.find(kind);
    if (found == shapes_.end()) {
        const std::pair<const char*, const char*> names =
            kind == missions::VehicleMode::Hk
                ? std::pair<const char*, const char*>{DmVehicleModels::parked_hk,
                                                      DmVehicleModels::driven_hk}
                : std::pair<const char*, const char*>{
                      DmVehicleModels::parked_jeep,
                      DmVehicleModels::driven_jeep};
        const enemies::EnemyModelInfo* model = models_.get(names.first);
        if (model == nullptr) {
            model = models_.get(names.second);
        }

        std::optional<Shape> built;
        if (model != nullptr) {
            built = Shape{LevelCollision::faces(*model->model), model->foot_y};
            if (kind == missions::VehicleMode::Hk) {
                add_belly(built->faces, built->foot_y);
            }
        }
        found = shapes_.emplace(kind, std::move(built)).first;
    }

    return found->second ? &*found->second : nullptr;
}

}  // namespace skynet::net
