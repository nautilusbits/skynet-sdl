#include "editor/entity_picking.h"

#include <algorithm>
#include <map>
#include <utility>

#include "editor/editor_world.h"
#include "world/baking/map_block.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {
namespace {

using retroeng::Vec3;
using retroeng::editor::PickRay;
using retroeng::editor::PickTarget;
using retroeng::editor::Picker;
using retroeng::physics::HeightField;

/// The nearest hit among `skip`'s complement, within `far`.
std::optional<int> nearest_skipping(
    const PickRay& ray, const std::vector<PickTarget>& targets, float far,
    const std::set<int>& skip) {
    std::vector<PickTarget> kept;
    kept.reserve(targets.size());
    for (const PickTarget& target : targets) {
        if (skip.count(target.key) == 0) {
            kept.push_back(target);
        }
    }
    const std::optional<retroeng::editor::PickHit> hit =
        Picker::nearest(ray, kept, far);
    if (!hit) {
        return std::nullopt;
    }
    return hit->key;
}

}  // namespace

const Vec3 EntityPicking::point_half(48.0f, 48.0f, 48.0f);
const Vec3 EntityPicking::robot_half(64.0f, 96.0f, 64.0f);

EntityPicking::EntityPicking(const formats::MapFile& map,
                             const baking::MapBlock& block) {
    std::map<int, std::vector<Vec3>> corners;
    for (const baking::BlockCollider& collider : block.colliders) {
        std::vector<Vec3>& into = corners[collider.offset];
        into.insert(into.end(), collider.corners.begin(),
                    collider.corners.end());
    }
    for (const auto& [offset, tri] : corners) {
        if (tri.size() >= 3) {
            targets_.push_back(PickTarget::of_triangles(offset, tri.data(),
                                                        tri.size()));
        }
    }

    std::set<int> keys;
    for (const PickTarget& target : targets_) {
        keys.insert(target.key);
    }
    for (const baking::BlockSpriteGroup& group : block.sprites) {
        for (const baking::BlockSprite& sprite : group.sprites) {
            if (keys.count(sprite.offset) != 0) {
                continue;
            }
            const Vec3 half(sprite.size.x * 0.5f, sprite.size.y * 0.5f,
                            sprite.size.x * 0.5f);
            targets_.push_back(
                PickTarget::around(sprite.offset, sprite.centre, half));
            keys.insert(sprite.offset);
        }
    }

    for (const formats::MapEntity& e : map.entities()) {
        if (keys.count(e.file_offset) != 0) {
            continue;
        }
        const Vec3 at = behaviour::BehaviourModel::position(e);
        targets_.push_back(
            EditorWorld::kind_of(e) == EntityKind::Robot
                ? PickTarget::around(
                      e.file_offset,
                      at + Vec3(0.0f, robot_half.y, 0.0f), robot_half)
                : PickTarget::around(e.file_offset, at, point_half));
        keys.insert(e.file_offset);
    }

    std::sort(targets_.begin(), targets_.end(),
              [](const PickTarget& a, const PickTarget& b) {
                  return a.key < b.key;
              });
    for (const PickTarget& target : targets_) {
        if (target.has_triangles()) {
            mesh_targets_.push_back(target);
        }
    }
}

const PickTarget* EntityPicking::target(int offset) const {
    const auto at = std::lower_bound(
        targets_.begin(), targets_.end(), offset,
        [](const PickTarget& target, int key) { return target.key < key; });
    if (at == targets_.end() || at->key != offset) {
        return nullptr;
    }
    return &*at;
}

std::optional<int> EntityPicking::pick(const PickRay& ray, float far) const {
    const std::optional<retroeng::editor::PickHit> hit =
        Picker::nearest(ray, targets_, far);
    if (!hit) {
        return std::nullopt;
    }
    return hit->key;
}

std::optional<int> EntityPicking::pick(const PickRay& ray,
                                       const HeightField* ground) const {
    return pick(ray, ground != nullptr ? ground_distance(ray, *ground)
                                       : std::numeric_limits<float>::max());
}

std::optional<int> EntityPicking::pick(const PickRay& ray,
                                       const HeightField* ground,
                                       const std::set<int>& skip) const {
    return nearest_skipping(
        ray, targets_,
        ground != nullptr ? ground_distance(ray, *ground)
                          : std::numeric_limits<float>::max(),
        skip);
}

std::optional<Vec3> EntityPicking::surface(const PickRay& ray,
                                           const HeightField* ground) const {
    float hit = std::numeric_limits<float>::max();
    if (const std::optional<retroeng::editor::PickHit> found =
            Picker::nearest(ray, mesh_targets_)) {
        hit = found->distance;
    }
    if (ground != nullptr) {
        hit = std::min(hit, ground_distance(ray, *ground));
    }

    if (hit == std::numeric_limits<float>::max()) {
        return std::nullopt;
    }
    return ray.at(hit);
}

float EntityPicking::ground_distance(const PickRay& ray,
                                     const HeightField& ground, float reach,
                                     float step) {
    const auto under = [&](float t) {
        const Vec3 p = ray.at(t);
        return p.y < ground.height_at(p.x, p.z);
    };

    if (under(0.0f)) {
        return std::numeric_limits<float>::max();
    }

    for (float t = step; t <= reach; t += step) {
        if (!under(t)) {
            continue;
        }

        float lo = t - step;
        float hi = t;
        while (hi - lo > 1.0f) {
            const float mid = (lo + hi) * 0.5f;
            if (under(mid)) {
                hi = mid;
            } else {
                lo = mid;
            }
        }

        return hi;
    }

    return std::numeric_limits<float>::max();
}

}  // namespace skynet::editor
