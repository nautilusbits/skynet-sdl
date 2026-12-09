#include "world/behaviour/path_vehicle.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "world/behaviour/tick_window.h"

namespace skynet::behaviour {

using formats::MapEntity;
using formats::MapEntityVariant;
using retroeng::Vec3;

namespace {

constexpr float tau = 6.28318530717958647692f;
constexpr float pi = tau * 0.5f;

/// MathF.Sign: 1, -1, or 0 at zero.
float sign_of(float value) {
    return value > 0.0f ? 1.0f : value < 0.0f ? -1.0f : 0.0f;
}

}  // namespace

PathVehicle::PathVehicle(PathHost& host, const MapEntity& marker)
    : host_(&host),
      id_(marker.file_offset),
      head_(marker.link_next),
      vehicle_type_(marker.enemy_type),
      convoy_(marker.convoy) {
    const Vec3 at{static_cast<float>(marker.x),
                  -static_cast<float>(marker.y + marker_lift),
                  -static_cast<float>(marker.z)};
    spawn_ = at;
    position_ = at;
}

const MapEntity* PathVehicle::record(int offset) const {
    if (offset <= 0) {
        return nullptr;
    }
    return host_->map().try_get_entity_at(offset);
}

Vec3 PathVehicle::pos(const MapEntity& e) {
    return Vec3{static_cast<float>(e.x), -static_cast<float>(e.y),
                -static_cast<float>(e.z)};
}

void PathVehicle::stand_at(const Vec3& at) {
    if (target_ == 0 && position_ == spawn_) {
        position_ = at;
    }
    spawn_ = at;
}

void PathVehicle::tick(float dt, const Vec3& player) {
    if (dead_ || finished_) {
        return;
    }

    const int runs = ticks_from(player);
    if (convoy_ && in_window(player)) {
        started_ = true;  // 0x129d8f -> the always-active list
    }

    for (int i = 0; i < runs && !finished_; ++i) {
        drive(dt);
    }
}

int PathVehicle::ticks_from(const Vec3& player) const {
    return (in_window(player) ? 1 : 0) + (convoy_ && started_ ? 1 : 0);
}

bool PathVehicle::in_window(const Vec3& player) const {
    return TickWindow::contains(position_, player);
}

void PathVehicle::drive(float dt) {
    const MapEntity* cur = record(target_);
    if (cur == nullptr) {
        // Pick the path up at its head, without looking at its bit.
        cur = record(head_);
        if (cur == nullptr) {
            return;
        }

        target_ = cur->file_offset;
        speed_ = 0.0f;
        target_speed_ = speed_k * (position_ - pos(*cur)).length();
    } else if (!host_->enabled(cur->file_offset)) {
        target_speed_ = 0.0f;
        stop_path();
    } else if ((position_ - pos(*cur)).length() <= reach) {
        const int link = host_->link(cur->file_offset);
        const MapEntity* next = link > 0 ? record(link) : nullptr;
        if (next == nullptr) {
            target_speed_ = 0.0f;
            stop_path();
        } else if (next->variant() == MapEntityVariant::Sprite &&
                   next->marker_type >= 0 &&
                   host_->enabled(next->file_offset)) {
            if (next->marker_type == marker_path_loop) {
                next = record(head_);
            }

            if (next != nullptr) {
                target_speed_ = speed_k * (pos(*cur) - pos(*next)).length();
                target_ = next->file_offset;
                cur = next;
            }
        } else {
            // The end of the path: fire it once, cut the link, coast to a stop.
            host_->path_ended(id_, cur->file_offset, next->file_offset);
            finished_ = true;
            target_speed_ = 0.0f;
            return;
        }
    }

    const Vec3 to = pos(*cur) - position_;
    const float len = to.length();
    if (len > 0.001f) {
        if (target_speed_ > 0.0f) {
            const float want = std::atan2(-to.x, -to.z);
            const float amount = wrap(want - yaw_);
            yaw_ += std::clamp(amount, -turn * dt, turn * dt);
        }

        position_ += to / len * (speed_ * dt);
    }

    const float dv = target_speed_ - speed_;
    speed_ += std::clamp(sign_of(dv) * accel * dt, -std::fabs(dv),
                         std::fabs(dv));
}

float PathVehicle::wrap(float a) {
    a = std::fmod(a, tau);
    return a > pi ? a - tau : a < -pi ? a + tau : a;
}

void PathVehicle::stop_path() {
    const MapEntity* cur = record(head_);
    for (int hops = 0; cur != nullptr && hops < max_hops; ++hops) {
        host_->clear_enable_of(cur->file_offset);
        const int link = host_->link(cur->file_offset);
        if (cur->is_actor() || link < 1) {
            return;
        }

        cur = record(link);
    }
}

float PathVehicle::drive_seconds(float dt, float cap) const {
    Vec3 at = position_;
    const MapEntity* cur = record(head_);
    if (cur == nullptr) {
        return 0.0f;
    }

    float v = 0.0f;
    float want = speed_k * (at - pos(*cur)).length();
    float t = 0.0f;
    int hops = 0;
    while (t < cap) {
        if ((at - pos(*cur)).length() <= reach) {
            const MapEntity* next =
                cur->link_next > 0 ? record(cur->link_next) : nullptr;
            if (next == nullptr ||
                next->variant() != MapEntityVariant::Sprite ||
                next->marker_type < 0 ||
                next->marker_type == marker_path_loop || hops >= max_hops) {
                return t;
            }

            want = speed_k * (pos(*cur) - pos(*next)).length();
            cur = next;
            ++hops;
        }

        const Vec3 to = pos(*cur) - at;
        const float len = to.length();
        if (len > 0.001f) {
            at += to / len * std::fmin(v * dt, len);
        }

        const float dv = want - v;
        v += std::clamp(sign_of(dv) * accel * dt, -std::fabs(dv),
                        std::fabs(dv));
        t += dt;
    }

    return cap;
}

PathVehicleSnapshot PathVehicle::snapshot() const {
    PathVehicleSnapshot s;
    s.id = id_;
    s.started = started_;
    s.position = position_;
    s.yaw = yaw_;
    s.target = target_;
    s.speed = speed_;
    s.target_speed = target_speed_;
    s.finished = finished_;
    s.dead = dead_;
    return s;
}

void PathVehicle::restore(const PathVehicleSnapshot& s) {
    started_ = s.started;
    position_ = s.position;
    yaw_ = s.yaw;
    target_ = s.target;
    speed_ = s.speed;
    target_speed_ = s.target_speed;
    finished_ = s.finished;
    dead_ = s.dead;
}

void PathVehicle::reset() {
    position_ = spawn_;
    yaw_ = 0.0f;
    target_ = 0;
    speed_ = 0.0f;
    target_speed_ = 0.0f;
    finished_ = false;
    started_ = false;
}

std::string PathVehicle::to_string() const {
    char buffer[160];
    std::snprintf(buffer, sizeof(buffer),
                  "@%05x type %d head %05x target %05x speed %lld/%lld", id_,
                  vehicle_type_, head_, target_,
                  static_cast<long long>(std::llround(speed_)),
                  static_cast<long long>(std::llround(target_speed_)));
    return buffer;
}

// --------------------------------------------------------------- PathVehicles

PathVehicles::PathVehicles(PathHost& host,
                           const std::vector<const MapEntity*>& markers) {
    for (const MapEntity* e : markers) {
        if (e != nullptr && e->link_next > 0) {
            all_.insert_or_assign(e->file_offset, PathVehicle(host, *e));
        }
    }
}

PathVehicle* PathVehicles::get(int marker) {
    const auto it = all_.find(marker);
    return it == all_.end() ? nullptr : &it->second;
}

const PathVehicle* PathVehicles::get(int marker) const {
    const auto it = all_.find(marker);
    return it == all_.end() ? nullptr : &it->second;
}

void PathVehicles::tick(float dt, const Vec3& player) {
    for (auto& entry : all_) {
        entry.second.tick(dt, player);
    }
}

std::vector<PathVehicleSnapshot> PathVehicles::snapshot() const {
    std::vector<PathVehicleSnapshot> out;
    out.reserve(all_.size());
    for (const auto& entry : all_) {
        out.push_back(entry.second.snapshot());
    }
    return out;
}

void PathVehicles::hash_into(retroeng::StateHash& h) const {
    std::uint64_t sum = 0;
    for (const auto& entry : all_) {
        const PathVehicle& vehicle = entry.second;
        retroeng::StateHash piece;
        piece.add(vehicle.started());
        piece.add(vehicle.position());
        piece.add(vehicle.yaw());
        piece.add(vehicle.target());
        piece.add(vehicle.speed());
        piece.add(vehicle.target_speed());
        piece.add(vehicle.finished());
        piece.add(vehicle.dead());
        sum += retroeng::StateHash::entry(vehicle.id(), piece);
    }

    h.add_unordered(sum);
}

void PathVehicles::restore(const std::vector<PathVehicleSnapshot>& vehicles) {
    for (const PathVehicleSnapshot& s : vehicles) {
        auto it = all_.find(s.id);
        if (it != all_.end()) {
            it->second.restore(s);
        }
    }
}

bool PathVehicles::try_get_pose(int marker, Vec3& position, float& yaw) const {
    const PathVehicle* vehicle = get(marker);
    if (vehicle != nullptr) {
        position = vehicle->position();
        yaw = vehicle->yaw();
        return true;
    }

    position = Vec3{};
    yaw = 0.0f;
    return false;
}

void PathVehicles::kill(int marker) {
    auto it = all_.find(marker);
    if (it != all_.end()) {
        it->second.set_dead(true);
    }
}

}  // namespace skynet::behaviour
