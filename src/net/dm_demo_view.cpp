#include "net/dm_demo_view.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <vector>

#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_avatar_table.h"
#include "retroeng/core/log.h"
#include "retroeng/net/net_reader.h"
#include "retroeng/physics/collision_world.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

using missions::VehicleMode;
using retroeng::Vec3;
using retroeng::net::ByteSpan;

namespace {

/// The chase camera's distance behind a soldier, a jeep, an HK.
constexpr float chase_foot = 200.0f;
constexpr float chase_jeep = 420.0f;
constexpr float chase_hk = 650.0f;
/// The camera's own room (a sphere: a ray slips past corners) and the gap it
/// keeps from a wall.
constexpr float lens_radius = 16.0f;
constexpr float lens_gap = 8.0f;
/// Never nearer the head than this.
constexpr float chase_nearest = 20.0f;

float chase_distance(VehicleMode seat) {
    switch (seat) {
        case VehicleMode::Jeep:
            return chase_jeep;
        case VehicleMode::Hk:
            return chase_hk;
        default:
            return chase_foot;
    }
}

const char* seat_name(VehicleMode seat) {
    switch (seat) {
        case VehicleMode::Jeep:
            return "the jeep";
        case VehicleMode::Hk:
            return "an HK";
        default:
            return "on foot";
    }
}

}  // namespace

DmDemoView::DmDemoView(campaign::GameSession& session, const DmLink& link,
                       const DmBodies& bodies, DmNetLines& lines,
                       NetDemoPlayer& player)
    : camera(player.local_id != 0 ? Camera::FirstPerson : Camera::Chase),
      session_(session),
      link_(link),
      bodies_(bodies),
      lines_(lines),
      player_(player),
      follow_(player.local_id) {}

bool DmDemoView::own_view() const {
    return camera == Camera::FirstPerson && follow_ == link_.local_id() &&
           link_.local_id() != 0;
}

int DmDemoView::hidden() const {
    return camera == Camera::FirstPerson && follow_ != link_.local_id()
               ? follow_
               : std::numeric_limits<int>::min();
}

std::string DmDemoView::follow_next(int step) {
    std::vector<int> ids;
    for (const auto& [id, player] : link_.players()) {
        (void)player;
        const bool has = id == link_.local_id() ? link_.local_id() != 0
                                                : bodies_.find(id) != nullptr;
        if (has) {
            ids.push_back(id);
        }
    }
    if (ids.empty()) {
        return "nobody to follow";
    }

    const auto found = std::find(ids.begin(), ids.end(), follow_);
    const int at = found != ids.end()
                       ? static_cast<int>(found - ids.begin())
                       : -1;
    const int count = static_cast<int>(ids.size());
    const int from = at < 0 ? (step > 0 ? -1 : 0) : at;
    const int index = ((from + step) % count + count) % count;
    follow_ = ids[static_cast<std::size_t>(index)];
    chase_.reset();
    if (camera == Camera::Free) {
        camera = Camera::Chase;
    }
    return lines_.name_of(follow_);
}

bool DmDemoView::follow_player(int id) {
    const bool own = id == link_.local_id() && link_.local_id() != 0;
    if (!own && bodies_.find(id) == nullptr) {
        return false;
    }
    follow_ = id;
    chase_.reset();
    return true;
}

bool DmDemoView::follow_rider(VehicleMode mode) {
    // The riders in id order; the one after the followed player first.
    std::vector<int> riders;
    for (const auto& [id, avatar] : bodies_.all()) {
        if (avatar.is_alive && avatar.visible() && avatar.vehicle() == mode) {
            riders.push_back(id);
        }
    }
    if (riders.empty()) {
        return false;
    }

    const auto next = std::upper_bound(riders.begin(), riders.end(), follow_);
    return follow_player(next != riders.end() ? *next : riders.front());
}

void DmDemoView::log_seats() {
    for (const auto& [id, avatar] : bodies_.all()) {
        const VehicleMode seat =
            avatar.is_alive ? avatar.vehicle() : VehicleMode::Foot;
        const auto found = seats_.find(id);
        const VehicleMode was =
            found != seats_.end() ? found->second : VehicleMode::Foot;
        seats_[id] = seat;
        if (seat == was) {
            continue;
        }

        char text[160];
        std::snprintf(text, sizeof text, "%.1f s: player %d %s %s",
                      player_.time, id, lines_.name_of(id).c_str(),
                      seat_name(seat));
        retroeng::Log::info("Demo", text);
    }
}

void DmDemoView::take_local(const std::function<void(const State&)>& state,
                            const std::function<void()>& fired) {
    for (const std::vector<std::uint8_t>& data : player_.due_local) {
        if (data.empty()) {
            continue;
        }
        retroeng::net::NetReader reader(ByteSpan{
            data.data() + 1, data.size() - 1});
        switch (data[0]) {
            case NetDemoLocal::state: {
                State read;
                read.spawned = reader.boolean();
                read.health = reader.f32();
                read.armour = reader.f32();
                read.dead = reader.boolean();
                state(read);
                break;
            }
            case NetDemoLocal::fire: {
                const int weapon = reader.i32();
                const Vec3 from = reader.vec3();
                const Vec3 dir = reader.vec3();
                fired();
                if (self_ != nullptr) {
                    self_->fired();
                }
                session_.weapons().remote_fire(weapon, from, dir, self_.get());
                break;
            }
            default:
                break;
        }
    }
    player_.due_local.clear();
}

void DmDemoView::step(float seconds, Seat seat) {
    session_.player().noclip = true;
    std::optional<NetDemoPose> pose;
    if (link_.local_id() != 0 && seat != Seat::None) {
        pose = player_.pose_at(player_.time);
    }
    if (pose.has_value()) {
        pose_body(*pose, seat);
    }

    if (self_) {
        self_->step(seconds);
    }
    log_seats();
    if (camera == Camera::Free) {
        return;
    }

    if (const std::optional<Eye> at = target(pose)) {
        place(*at, seconds);
    }
}

void DmDemoView::pose_body(const NetDemoPose& own, Seat seat) {
    if (session_.soldier().alive()) {
        if (!self_) {
            self_ = std::make_unique<DmAvatar>(
                link_.local_id(), lines_.name_of(link_.local_id()),
                link_.local_class());
        }
        self_->cls = link_.local_class();
        const auto me = link_.players().find(link_.local_id());
        self_->avatar = me != link_.players().end()
                            ? me->second.avatar
                            : DmAvatarTable::for_class(link_.local_class());
        if (!self_->is_alive) {
            self_->spawn_at(own.feet, own.yaw);
        }
        self_->apply_pose(own.feet, own.yaw, own.pitch, own.flags, own.car_yaw);
    } else if (self_) {
        self_->die();
    }

    weapons::Inventory& inventory = session_.weapons().inventory();
    if (own.weapon > 0 &&
        own.weapon <
            static_cast<int>(session_.weapons().table().weapons.size()) &&
        own.weapon != inventory.primary() && seat == Seat::Foot) {
        inventory.grant(own.weapon);
        inventory.select(own.weapon);
    }
}

std::optional<DmDemoView::Eye> DmDemoView::target(
    const std::optional<NetDemoPose>& pose) const {
    if (follow_ == link_.local_id() && link_.local_id() != 0) {
        if (!pose.has_value()) {
            return std::nullopt;
        }
        return Eye{pose->feet, pose->yaw, pose->pitch, pose->eye};
    }

    const DmAvatar* avatar = bodies_.find(follow_);
    if (avatar == nullptr || !avatar->visible()) {
        return std::nullopt;
    }
    // A jeep's chase looks along the car, not the swinging turret.
    const VehicleMode seat = avatar->vehicle();
    return Eye{avatar->position,
               seat == VehicleMode::Jeep ? avatar->car_yaw : avatar->yaw,
               avatar->pitch,
               seat == VehicleMode::Foot
                   ? player::PlayerController::eye_height
                   : DmAvatar::vehicle_radius(seat) * 1.5f,
               seat};
}

void DmDemoView::place(const Eye& at, float seconds) {
    player::PlayerController& player = session_.player();
    if (camera == Camera::FirstPerson) {
        player.place(at.feet, at.yaw, at.pitch, at.eye);
        return;
    }

    // The camera's sphere swept back from the head: as far as the level lets.
    retroeng::physics::CollisionWorld& world = session_.world();
    const auto clear = [&world](const Vec3& head, const Vec3& back,
                                float distance) {
        retroeng::physics::Hit hit;
        if (!world.sweep_sphere(head, lens_radius, back * distance, hit)) {
            return distance;
        }
        return std::max(hit.time * distance - lens_gap, chase_nearest);
    };
    const Vec3 head = at.feet + Vec3{0.0f, at.eye, 0.0f};
    const ChaseCamera::Shot shot = chase_.step(
        seconds, ChaseCamera::Target{head, at.yaw, chase_distance(at.seat)},
        clear);
    player.place(shot.eye - Vec3{0.0f, at.eye, 0.0f}, shot.yaw, shot.pitch,
                 at.eye);
}

}  // namespace skynet::net
