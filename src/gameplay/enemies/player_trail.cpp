// Port of SkyNet.Game/Enemies/PlayerTrail.cs.

#include "gameplay/enemies/player_trail.h"

#include <algorithm>

namespace skynet::enemies {
namespace {

/// A new point once the soldier is farther than this from the newest.
constexpr float spacing = 5.0f;

}  // namespace

void PlayerTrail::record(const retroeng::Vec3& feet, int stamp) {
    if (!ready_) {
        stamps_.fill(0);
        points_.fill(feet);
        head_ = 0;
        ready_ = true;
        return;
    }

    if (retroeng::distance(feet, points_[static_cast<std::size_t>(head_)]) <=
        spacing) {
        return;
    }

    head_ = (head_ + 1) % length;
    stamps_[static_cast<std::size_t>(head_)] = stamp;
    points_[static_cast<std::size_t>(head_)] = feet;
}

int PlayerTrail::ahead(int node, int stamp, int n) const {
    const int j = (node + n) % length;
    return holds(node, stamp) && usable(j, stamp, Later::Ahead) ? j : -1;
}

int PlayerTrail::back(int node, int stamp, int n) const {
    const int j = (node - n + length) % length;
    return holds(node, stamp) && usable(j, stamp, Later::Back) ? j : -1;
}

bool PlayerTrail::holds(int node, int stamp) const {
    return stamp > 0 && stamps_[static_cast<std::size_t>(node)] == stamp;
}

bool PlayerTrail::usable(int j, int stamp, Later way) const {
    const int s = stamps_[static_cast<std::size_t>(j)];
    return s > 0 && (way == Later::Ahead ? s >= stamp : s <= stamp);
}

SavedTrail PlayerTrail::save(double clock) const {
    SavedTrail saved;
    saved.clock = clock;
    saved.head = head_;
    saved.stamps.assign(stamps_.begin(), stamps_.end());
    saved.points.assign(points_.begin(), points_.end());
    return saved;
}

void PlayerTrail::restore(const SavedTrail& saved) {
    if (saved.stamps.size() != static_cast<std::size_t>(length) ||
        saved.points.size() != static_cast<std::size_t>(length) ||
        saved.head < 0 || saved.head >= length) {
        return;
    }

    std::copy(saved.stamps.begin(), saved.stamps.end(), stamps_.begin());
    std::copy(saved.points.begin(), saved.points.end(), points_.begin());
    head_ = saved.head;
    ready_ = true;
}

}  // namespace skynet::enemies
