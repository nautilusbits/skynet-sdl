// Port of SkyNet.Game/Enemies/RobotColliders.cs.

#include "gameplay/enemies/robot_colliders.h"

#include <algorithm>
#include <utility>

#include "formats/model3d.h"
#include "world/collision/level_collision.h"
#include "world/collision/finite_push.h"
#include "gameplay/enemies/robots.h"

namespace skynet::enemies {
namespace {

using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::Triangle;

/// The gap depenetration leaves between the body and a robot.
constexpr float skin = 0.25f;
/// A push shorter than this is a body resting against a robot, not one
/// driven into.
constexpr float min_push = 0.5f;

}  // namespace

RobotColliders::RobotColliders(std::function<Robots*()> robots)
    : robots_(std::move(robots)) {
    alone_.add(*this);
}

Box RobotColliders::bounds() const {
    Box b = Box::empty();
    Robots* robots = current();
    if (robots == nullptr) {
        return b;
    }

    for (const std::unique_ptr<Enemy>& r : robots->all()) {
        if (!blocks(*r)) {
            continue;
        }

        for (EnemyPart* p : r->segments()) {
            if (const Placed* placed = place(*p)) {
                b = b.union_with(placed->bounds);
            }
        }
    }

    return b;
}

void RobotColliders::gather(const Box& box, std::vector<Triangle>& into) const {
    Robots* robots = current();
    if (robots == nullptr) {
        return;
    }

    for (const std::unique_ptr<Enemy>& r : robots->all()) {
        const bool wanted =
            only_ == nullptr ? !passing(r.get()) : r.get() == only_;
        if (!wanted || !blocks(*r)) {
            continue;
        }

        for (EnemyPart* p : r->segments()) {
            gather(*p, box, into);
        }
    }
}

Vec3 RobotColliders::free(const retroeng::physics::SphereBody& body,
                          const Vec3& feet,
                          retroeng::physics::CollisionWorld& world) {
    // Forget the robots it has walked out of: they block again.
    for (int i = static_cast<int>(passing_.size()) - 1; i >= 0; --i) {
        if (!touches(*passing_[static_cast<std::size_t>(i)], body, feet)) {
            passing_.erase(passing_.begin() + i);
        }
    }

    touched_ = false;
    Robots* robots = current();
    if (robots == nullptr || !alone_.overlaps(body, feet)) {
        return feet;
    }

    touched_ = true;

    Vec3 push = collision::finite_push(alone_, body, feet, skin);
    if (push.length() < min_push) {
        return feet;
    }

    push.y = 0.0f;
    if (push.length() >= min_push && !world.overlaps(body, feet + push)) {
        return feet + push;
    }

    // No room: DOS lets a robot overlap the soldier (robots never test him).
    for (const std::unique_ptr<Enemy>& r : robots->all()) {
        if (!passing(r.get()) && blocks(*r) && touches(*r, body, feet)) {
            passing_.push_back(r.get());
        }
    }

    return feet;
}

Robots* RobotColliders::current() const {
    Robots* robots = robots_ ? robots_() : nullptr;
    if (robots != for_) {
        for_ = robots;
        placed_.clear();
        passing_.clear();
    }

    return robots;
}

bool RobotColliders::reaches(const retroeng::physics::SphereBody& body,
                             const Vec3& feet, float reach) {
    if (current() == nullptr) {
        return false;
    }

    const retroeng::physics::SphereBody grown(body.radius() + reach,
                                              body.offsets());
    return alone_.overlaps(grown, feet);
}

bool RobotColliders::blocks(const Enemy& r) {
    return r.alive() && !(r.on_path() && r.is_flying());
}

bool RobotColliders::passing(const Enemy* robot) const {
    return std::find(passing_.begin(), passing_.end(), robot) !=
           passing_.end();
}

bool RobotColliders::touches(const Enemy& r,
                             const retroeng::physics::SphereBody& body,
                             const Vec3& feet) {
    only_ = &r;
    const bool hit = alone_.overlaps(body, feet);
    only_ = nullptr;
    return hit;
}

void RobotColliders::gather(EnemyPart& p, const Box& box,
                            std::vector<Triangle>& into) const {
    const Placed* placed = place(p);
    if (placed == nullptr || !placed->bounds.overlaps(box)) {
        return;
    }

    for (const Triangle& t : placed->triangles) {
        if (Box{t.min(), t.max()}.overlaps(box)) {
            into.push_back(t);
        }
    }
}

RobotColliders::Placed* RobotColliders::place(EnemyPart& p) const {
    if (p.model == nullptr || p.model->model == nullptr || p.gone) {
        return nullptr;  // a shot-off segment's record is gone too
    }

    const formats::Model3D* model = p.model->model.get();
    auto shape = faces_.find(model);
    if (shape == faces_.end()) {
        shape = faces_.emplace(model, LevelCollision::faces(*model)).first;
    }

    Placed& placed = placed_[&p];
    if (placed.at && *placed.at == p.world) {
        return &placed;
    }

    const Faces& faces = shape->second;
    placed.triangles.resize(faces.size());
    Box bounds = Box::empty();
    for (std::size_t i = 0; i < faces.size(); ++i) {
        const std::array<Vec3, 3>& f = faces[i];
        const Triangle t{p.world.transform_point(f[0]),
                         p.world.transform_point(f[1]),
                         p.world.transform_point(f[2]), owner};
        placed.triangles[i] = t;
        bounds = bounds.include(t.a).include(t.b).include(t.c);
    }

    placed.at = p.world;
    placed.bounds = bounds;
    return &placed;
}

}  // namespace skynet::enemies
