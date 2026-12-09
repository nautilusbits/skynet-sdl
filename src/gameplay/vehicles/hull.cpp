#include "gameplay/vehicles/hull.h"

#include <algorithm>
#include <array>
#include <limits>

#include "gameplay/campaign/soldier.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"

namespace skynet::vehicles {
namespace {

/// DOS's jeep body (table 0x38e2d, DOS y down / z ahead): four spheres of 50,
/// 20 right of the driver, 55 up, along the car.
constexpr std::array<retroeng::Vec3, 4> jeep_spheres = {
    retroeng::Vec3{20.0f, 55.0f, 90.0f}, retroeng::Vec3{20.0f, 55.0f, 24.0f},
    retroeng::Vec3{20.0f, 55.0f, -23.0f}, retroeng::Vec3{20.0f, 55.0f, -85.0f}};
constexpr float jeep_sphere_radius = 50.0f;
/// DOS's HK body (table 0x38e71): one sphere of 80 at the eye.
constexpr float hk_sphere_radius = 80.0f;

}  // namespace

Hull::Hull(VehicleController& vehicle, campaign::Soldier* soldier)
    : points(points_for(vehicle.mode())), vehicle_(&vehicle),
      soldier_(soldier) {}

float Hull::points_for(missions::VehicleMode mode) {
    return mode == missions::VehicleMode::Hk ? hk_points : jeep_points;
}

float Hull::max_points() const { return points_for(vehicle_->mode()); }

float Hull::fraction() const {
    return std::clamp(points / max_points(), 0.0f, 1.0f);
}

retroeng::Vec3 Hull::centre() const {
    const player::PlayerController& body = vehicle_->body();
    return vehicle_->mode() == missions::VehicleMode::Jeep
               ? body.position +
                     retroeng::Vec3{0.0f, jeep_centre_height, 0.0f}
               : body.eye_position();
}

float Hull::radius() const {
    return vehicle_->mode() == missions::VehicleMode::Hk
               ? VehicleController::hk_radius
               : VehicleController::jeep_radius;
}

bool Hull::ray(const retroeng::Vec3& origin, const retroeng::Vec3& direction,
               float max, float& distance) const {
    if (vehicle_->mode() == missions::VehicleMode::Hk) {
        return DamageTargets::ray_sphere(origin, direction,
                                         vehicle_->body().eye_position(),
                                         hk_sphere_radius, distance) &&
               distance <= max;
    }

    // The car's frame (its position 0x23a70 and angles, set at 0x1362d3):
    // tilted, turned by its heading, at its position.
    const retroeng::Mat4 frame =
        retroeng::Mat4::create_rotation_z(vehicle_->tilt_roll()) *
        retroeng::Mat4::create_rotation_x(vehicle_->tilt_pitch()) *
        retroeng::Mat4::create_rotation_y(vehicle_->car_yaw) *
        retroeng::Mat4::create_translation(vehicle_->body().position);
    distance = std::numeric_limits<float>::max();
    for (const retroeng::Vec3& local : jeep_spheres) {
        float d = 0.0f;
        if (DamageTargets::ray_sphere(origin, direction,
                                      frame.transform_point(local),
                                      jeep_sphere_radius, d) &&
            d < distance) {
            distance = d;
        }
    }

    return distance <= max;
}

bool Hull::alive() const {
    return points > 0.0f && (soldier_ == nullptr || soldier_->alive());
}

void Hull::hit(float points_taken) {
    // God mode is the soldier's: the cheat sets only Soldier::god, and an
    // emptied hull kills him (Hull.cs: `soldier is { God: true }`).
    if (points_taken <= 0.0f || god ||
        (soldier_ != nullptr && soldier_->god) || !alive()) {
        return;
    }

    if (remote) {
        remote(points_taken);
        return;
    }

    points = std::max(0.0f, points - points_taken);
    if (hurt) {
        hurt(points_taken);
    }
    if (points <= 0.0f) {
        if (soldier_ != nullptr) {
            soldier_->health = 0.0f;
        }
        if (destroyed) {
            destroyed();
        }
    }
}

void Hull::reset() { points = max_points(); }

}  // namespace skynet::vehicles
