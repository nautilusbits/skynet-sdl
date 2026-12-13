#include "gameplay/enemies/enemy_part.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

#include "retroeng/physics/intersect.h"
#include "formats/model3d.h"
#include "gameplay/enemies/enemy.h"

namespace skynet::enemies {

EnemyPart::EnemyPart(int type_index, const formats::EnemyType* type,
                     const EnemyModelInfo* model, EnemyPart* parent,
                     const retroeng::Vec3& offset, float yaw, float pitch,
                     float roll)
    : type_index(type_index),
      type(type),
      model(model),
      parent(parent),
      offset(offset),
      rest_yaw(yaw),
      rest_pitch(pitch),
      roll(roll),
      yaw(yaw),
      pitch(pitch) {
    hp = full_hp();
}

retroeng::Mat4 EnemyPart::local() const {
    return retroeng::Mat4::create_rotation_y(yaw) *
           retroeng::Mat4::create_rotation_x(pitch) *
           retroeng::Mat4::create_rotation_z(-roll) *
           retroeng::Mat4::create_translation(offset);
}

std::vector<EnemyPart*> EnemyPart::walk() {
    std::vector<EnemyPart*> parts;
    parts.push_back(this);
    for (std::unique_ptr<EnemyPart>& child : children) {
        std::vector<EnemyPart*> below = child->walk();
        parts.insert(parts.end(), below.begin(), below.end());
    }
    return parts;
}

retroeng::Vec3 EnemyPart::forward() const {
    return world.transform_direction(retroeng::Vec3{0.0f, 0.0f, -1.0f})
        .normalized();
}

EnemyPart* EnemyPart::add(std::unique_ptr<EnemyPart> child) {
    EnemyPart* raw = child.get();
    children.push_back(std::move(child));
    return raw;
}

// ---------------------------------------------------------------- the target

namespace {

/// The model's radius field (.3D +0x0C, a little-endian int, 1/256 units).
constexpr std::size_t model_radius_field = 0x0C;
constexpr std::size_t model_radius_end = model_radius_field + 4;

using Frames = std::vector<std::vector<retroeng::physics::Triangle>>;

/// A frame's triangles in the model's own Y-up axes.
std::vector<retroeng::physics::Triangle> build(const formats::Model3D& model,
                                               int frame) {
    std::vector<retroeng::physics::Triangle> list;
    if (model.frames().empty()) {
        return list;
    }

    const auto& verts = model.frames()[static_cast<std::size_t>(frame)];
    const auto at = [&verts](int index) {
        const formats::Vec3f v =
            formats::Model3D::to_y_up(verts[static_cast<std::size_t>(index)]);
        return retroeng::Vec3{v.x, v.y, v.z};
    };
    const int count = static_cast<int>(verts.size());
    for (const formats::ModelFace& face : model.faces()) {
        for (const std::array<int, 3>& corner :
             formats::Model3D::triangle_fan(face)) {
            const int ia = face.indices[static_cast<std::size_t>(corner[0])];
            const int ib = face.indices[static_cast<std::size_t>(corner[1])];
            const int ic = face.indices[static_cast<std::size_t>(corner[2])];
            if (ia < count && ib < count && ic < count) {
                list.push_back({at(ia), at(ib), at(ic), -1});
            }
        }
    }

    return list;
}

/// Each model's triangles per frame, made on first use (C# keeps them in a
/// ConditionalWeakTable; here weak keys outlive no model).
const std::vector<retroeng::physics::Triangle>& triangles(
    const std::shared_ptr<const formats::Model3D>& model, int frame) {
    static std::mutex lock;
    static std::map<std::weak_ptr<const formats::Model3D>, Frames,
                    std::owner_less<std::weak_ptr<const formats::Model3D>>>
        shapes;
    const std::lock_guard<std::mutex> guard(lock);
    Frames& frames = shapes[model];
    if (frames.empty()) {
        frames.resize(std::max<std::size_t>(model->frames().size(), 1));
    }

    const std::size_t index = static_cast<std::size_t>(
        std::clamp(frame, 0, static_cast<int>(frames.size()) - 1));
    if (frames[index].empty()) {
        frames[index] = build(*model, static_cast<int>(index));
    }

    return frames[index];
}

}  // namespace

float EnemyPart::full_hp() const {
    return static_cast<float>(
        std::clamp(type != nullptr ? type->hit_points : 0, 0, max_hp));
}

float EnemyPart::model_radius(const EnemyModelInfo* model) {
    if (model == nullptr || model->model == nullptr ||
        model->model->header().size() < model_radius_end) {
        return Blast::pad;
    }

    const std::vector<std::uint8_t>& h = model->model->header();
    const std::uint32_t raw =
        static_cast<std::uint32_t>(h[model_radius_field]) |
        static_cast<std::uint32_t>(h[model_radius_field + 1]) << 8 |
        static_cast<std::uint32_t>(h[model_radius_field + 2]) << 16 |
        static_cast<std::uint32_t>(h[model_radius_field + 3]) << 24;
    return static_cast<float>(static_cast<std::int32_t>(raw)) / 256.0f;
}

retroeng::Vec3 EnemyPart::centre() const {
    if (model == nullptr) {
        return world.translation();
    }

    return world.transform_point((model->bounds.min + model->bounds.max) *
                                 0.5f);
}

float EnemyPart::radius() const {
    return model != nullptr
               ? (model->bounds.max - model->bounds.min).length() * 0.5f
               : 0.0f;
}

bool EnemyPart::alive() const {
    if (gone || robot == nullptr || robot->dead() || robot->hidden()) {
        return false;
    }

    return robot->alive() || this != &robot->root();
}

void EnemyPart::take_damage(const Damage& damage) {
    if (robot != nullptr) {
        robot->hit(*this, damage);
    }
}

const Damageable* EnemyPart::body() const {
    if (robot != nullptr) {
        return robot;
    }

    return this;
}

float EnemyPart::reach() const {
    if (model->tips.empty()) {
        return radius();
    }

    const int last = static_cast<int>(model->tips.size()) - 1;
    return model->tips[static_cast<std::size_t>(std::clamp(frame, 0, last))]
               .length() +
           1.0f;
}

bool EnemyPart::ray(const retroeng::Vec3& origin,
                    const retroeng::Vec3& direction, float max,
                    float& distance) const {
    retroeng::Vec3 normal;
    return nearest(origin, direction, max, distance, normal);
}

bool EnemyPart::nearest(const retroeng::Vec3& origin,
                        const retroeng::Vec3& direction, float max,
                        float& distance, retroeng::Vec3& normal) const {
    // The quick reject: the sphere round the origin through the drawn frame's
    // farthest vertex.
    distance = max;
    float near = 0.0f;
    if (model == nullptr || model->model == nullptr ||
        !DamageTargets::ray_sphere(origin, direction, world.translation(),
                                   reach(), near) ||
        near > max) {
        return false;
    }

    retroeng::Mat4 inverse = retroeng::Mat4::identity();
    if (!world.try_invert(inverse)) {
        return false;
    }

    const retroeng::Vec3 o = inverse.transform_point(origin);
    const retroeng::Vec3 d = inverse.transform_direction(direction);
    const retroeng::physics::Triangle* struck = nullptr;
    for (const retroeng::physics::Triangle& tri :
         triangles(model->model, frame)) {
        float t = 0.0f;
        if (retroeng::physics::intersect::ray(o, d, tri, t) && t <= distance) {
            distance = t;
            struck = &tri;
        }
    }

    if (struck == nullptr) {
        return false;
    }

    // The face's normal in world axes, turned to face the ray: both sides
    // strike.
    const retroeng::Vec3 a = world.transform_point(struck->a);
    const retroeng::Vec3 b = world.transform_point(struck->b);
    const retroeng::Vec3 c = world.transform_point(struck->c);
    const retroeng::Vec3 n = retroeng::cross(b - a, c - a);
    if (n.length_squared() < 1e-12f) {
        normal = -direction;
        return true;
    }

    normal = retroeng::normalize(n);
    if (retroeng::dot(normal, direction) > 0.0f) {
        normal = -normal;
    }
    return true;
}

retroeng::Vec3 EnemyPart::hit_normal(const retroeng::Vec3& origin,
                                     const retroeng::Vec3& direction,
                                     float max) const {
    float distance = 0.0f;
    retroeng::Vec3 normal;
    return nearest(origin, direction, max, distance, normal) ? normal
                                                              : -direction;
}

}  // namespace skynet::enemies
