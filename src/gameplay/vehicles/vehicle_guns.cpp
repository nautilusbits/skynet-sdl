#include "gameplay/vehicles/vehicle_guns.h"

#include <cstddef>

namespace skynet::vehicles {

int VehicleGuns::gun_of(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return 24;
        case missions::VehicleMode::Hk:
            return 21;
        default:
            return -1;
    }
}

int VehicleGuns::pod_of(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return 25;
        case missions::VehicleMode::Hk:
            return 22;
        default:
            return -1;
    }
}

std::vector<int> VehicleGuns::records(missions::VehicleMode mode) {
    if (mode == missions::VehicleMode::Foot) {
        return {};
    }
    return {gun_of(mode), pod_of(mode)};
}

void VehicleGuns::tick(weapons::Inventory& inventory, float dt) {
    const auto& pools = inventory.table().pools;
    if (static_cast<std::size_t>(energy_pool) >= pools.size()) {
        return;
    }
    const int max = pools[energy_pool].max;
    if (inventory.pool(energy_pool) >= max) {
        regen_carry_ = 0.0f;
        return;
    }

    regen_carry_ += regen_per_second * dt;
    const int whole = static_cast<int>(regen_carry_);
    regen_carry_ -= static_cast<float>(whole);
    inventory.add_ammo(energy_pool, whole);
}

std::optional<VehicleGuns::Triggered> VehicleGuns::trigger(
    bool secondary, weapons::Inventory& inventory) {
    const int record = secondary ? pod() : gun();
    if (record < 0) {
        return std::nullopt;
    }

    if (static_cast<std::size_t>(record) >= inventory.table().weapons.size()) {
        return std::nullopt;
    }

    Triggered out;
    out.record = record;
    out.mirror = secondary ? pod_mirror_ : gun_mirror_;
    return out;
}

void VehicleGuns::fired(bool secondary, weapons::FireResult result) {
    if (result != weapons::FireResult::Fired) {
        return;
    }

    if (secondary) {
        pod_mirror_ = !pod_mirror_;
    } else {
        gun_mirror_ = !gun_mirror_;
    }
}

weapons::Shooter VehicleGuns::aim(const weapons::Shooter& shooter) {
    if (mode_ != missions::VehicleMode::Jeep) {
        return shooter;
    }
    weapons::Shooter out = shooter;
    out.velocity = retroeng::Vec3{};
    return out;
}

}  // namespace skynet::vehicles
