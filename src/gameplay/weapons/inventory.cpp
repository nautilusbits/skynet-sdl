#include "gameplay/weapons/inventory.h"

#include <algorithm>
#include <cstddef>

namespace skynet::weapons {

Inventory::Inventory(const WeaponTable& table)
    : table_(table),
      owned_(table.weapons.size(), false),
      pools_(table.pools.size(), 0),
      cooldowns_(table.weapons.size(), 0.0f) {
    reset();
}

const std::array<std::vector<int>, 7> Inventory::key_groups{{
    {0, 13}, {3, 2, 1, 12}, {4}, {5}, {6}, {8, 7}, {11, 10, 9}}};

void Inventory::reset() {
    std::fill(owned_.begin(), owned_.end(), false);
    for (const int record : table_.start_list) {
        if (record >= 0 && record < static_cast<int>(owned_.size())) {
            owned_[static_cast<std::size_t>(record)] = true;
        }
    }

    for (std::size_t p = 0; p < pools_.size(); ++p) {
        pools_[p] = table_.pools[p].initial;
    }

    primary_ = owns(default_primary) ? default_primary : 0;
    thrown_ = default_thrown;
    std::fill(cooldowns_.begin(), cooldowns_.end(), 0.0f);
    mounted_cooldown_ = 0.0f;
    throw_cooldown_ = 0.0f;
    since_select_ = since_thrown_ = switch_lock;
    group_ = -1;
}

InventoryState Inventory::save() const {
    return InventoryState{owned_, pools_, primary_, thrown_};
}

void Inventory::restore(const InventoryState& state) {
    const std::size_t owned_count = std::min(state.owned.size(), owned_.size());
    for (std::size_t i = 0; i < owned_count; ++i) {
        owned_[i] = state.owned[i];
    }
    const std::size_t pool_count = std::min(state.pools.size(), pools_.size());
    for (std::size_t i = 0; i < pool_count; ++i) {
        pools_[i] = state.pools[i];
    }
    primary_ = state.primary;
    thrown_ = state.thrown;
    std::fill(cooldowns_.begin(), cooldowns_.end(), 0.0f);
    mounted_cooldown_ = 0.0f;
    throw_cooldown_ = 0.0f;
    since_select_ = since_thrown_ = switch_lock;
    group_ = -1;
}

bool Inventory::owns(int record) const {
    return record >= 0 && record < static_cast<int>(owned_.size()) &&
           owned_[static_cast<std::size_t>(record)];
}

void Inventory::grant(int record) {
    if (record >= 0 && record < static_cast<int>(owned_.size())) {
        owned_[static_cast<std::size_t>(record)] = true;
    }
}

void Inventory::take(int record) {
    if (!owns(record)) {
        return;
    }

    owned_[static_cast<std::size_t>(record)] = false;
    // A gun taken away leaves the hand at once.
    since_select_ = switch_lock;
    if (primary_ == record && !cycle(1)) {
        primary_ = owns(default_primary) ? default_primary : 0;
    }
}

int Inventory::pool(int pool) const {
    return pool >= 0 && pool < static_cast<int>(pools_.size())
               ? pools_[static_cast<std::size_t>(pool)]
               : 0;
}

int Inventory::add_ammo(int pool, int amount) {
    if (pool < 0 || pool >= static_cast<int>(pools_.size())) {
        return 0;
    }

    const std::size_t index = static_cast<std::size_t>(pool);
    const int before = pools_[index];
    pools_[index] = std::clamp(before + amount, 0, table_.pools[index].max);
    return pools_[index] - before;
}

bool Inventory::pool_full(int pool) const {
    if (pool < 0 || pool >= static_cast<int>(pools_.size())) {
        return true;
    }

    const std::size_t index = static_cast<std::size_t>(pool);
    return pools_[index] >= table_.pools[index].max;
}

int Inventory::ammo_for(int record) const {
    const WeaponRecord& weapon =
        table_.weapons.at(static_cast<std::size_t>(record));
    return weapon.pool < 0 ? -1 : pool(weapon.pool);
}

float Inventory::fire_cooldown() const { return wait_of(primary_); }

float& Inventory::wait_of(int record) {
    return record >= WeaponTable::first_vehicle ||
                   static_cast<std::size_t>(record) >= cooldowns_.size()
               ? mounted_cooldown_
               : cooldowns_[static_cast<std::size_t>(record)];
}

float Inventory::wait_of(int record) const {
    return const_cast<Inventory*>(this)->wait_of(record);
}

void Inventory::count_down(float& wait, float seconds) {
    // A tick's float steps leave crumbs (0.2 - 12 * 1/60 ~ 1e-8): those count
    // as ready. The tick that runs a cooldown out keeps its overshoot (< 0)
    // for a held trigger's next shot, so 60 Hz ticks average DOS's 35 fps gap;
    // unused, it rests at 0 the next tick.
    const float left = wait - seconds;
    if (wait <= 0.0f) {
        wait = 0.0f;
    } else {
        wait = left > epsilon ? left : std::min(left, 0.0f);
    }
}

void Inventory::tick(float seconds) {
    // 0x125b76: only the record in hand counts down.
    count_down(wait_of(primary_), seconds);
    count_down(mounted_cooldown_, seconds);
    throw_cooldown_ =
        throw_cooldown_ - seconds > epsilon ? throw_cooldown_ - seconds : 0.0f;
    since_select_ += seconds;
    since_thrown_ += seconds;
}

bool Inventory::select(int record) {
    if (record == primary_ || !owns(record) ||
        record >= static_cast<int>(table_.weapons.size()) ||
        since_select_ < switch_lock) {
        return false;
    }

    primary_ = record;
    since_select_ = 0.0f;
    return true;
}

bool Inventory::cycle(int direction) {
    const int detector = owns(WeaponTable::motion_detector)
                             ? WeaponTable::motion_detector + 1
                             : cycle_count;
    const int n =
        std::min(detector, static_cast<int>(table_.weapons.size()));
    if (n <= 0) {
        return false;
    }

    int r = primary_;
    for (int k = 0; k < n; ++k) {
        r = ((r + direction) % n + n) % n;
        if (owns(r)) {
            // DOS's ring is a group too: the next number key starts afresh.
            group_ = -1;
            return select(r);
        }
    }
    return false;
}

bool Inventory::select_group(int group) {
    if (group < 0 || group >= static_cast<int>(key_groups.size())) {
        return false;
    }

    const std::vector<int>& list = key_groups[static_cast<std::size_t>(group)];
    const int n = static_cast<int>(list.size());
    int at = group == group_ ? group_at_ : -1;
    for (int k = 0; k < n; ++k) {
        at = (at + 1) % n;
        if (select(list[static_cast<std::size_t>(at)])) {
            group_ = group;
            group_at_ = at;
            return true;
        }
    }
    return false;
}

bool Inventory::cycle_thrown() {
    const int n = static_cast<int>(throw_keys.size());
    int at = -1;
    for (int i = 0; i < n; ++i) {
        if (throw_keys[static_cast<std::size_t>(i)] == thrown_) {
            at = i;
        }
    }

    for (int k = 1; k <= n; ++k) {
        const int r = throw_keys[static_cast<std::size_t>((at + k + n) % n)];
        if (ammo_for(r) != 0 && select_thrown(r)) {
            return true;
        }
    }
    return false;
}

bool Inventory::select_thrown(int record) {
    if (record == thrown_ || !owns(record) || record < WeaponTable::first_thrown ||
        record > WeaponTable::last_thrown || since_thrown_ < switch_lock) {
        return false;
    }

    // 0x125a85 zeroes the new item's cooldown.
    thrown_ = record;
    throw_cooldown_ = 0.0f;
    since_thrown_ = 0.0f;
    return true;
}

FireResult Inventory::try_fire(int record) {
    if (!owns(record)) {
        return FireResult::NotOwned;
    }

    float& wait = wait_of(record);
    if (wait > 0.0f) {
        return FireResult::Cooling;
    }

    const WeaponRecord& weapon =
        table_.weapons[static_cast<std::size_t>(record)];
    // 0x1261b1 re-arms the wait before it looks at the pool: dry clicks
    // repeat at the weapon's own rate.
    wait += weapon.cooldown();
    if (weapon.pool >= 0 && pool(weapon.pool) < weapon.cost) {
        return FireResult::Dry;
    }

    if (weapon.pool >= 0) {
        pools_[static_cast<std::size_t>(weapon.pool)] -= weapon.cost;
    }

    return FireResult::Fired;
}

FireResult Inventory::try_throw() {
    if (throw_cooldown_ > 0.0f) {
        return FireResult::Cooling;
    }

    const WeaponRecord& weapon =
        table_.weapons.at(static_cast<std::size_t>(thrown_));
    throw_cooldown_ = weapon.cooldown();
    const int cost = std::max(1, weapon.cost);
    if (weapon.pool >= 0 && pool(weapon.pool) < cost) {
        return FireResult::Empty;
    }

    if (weapon.pool >= 0) {
        pools_[static_cast<std::size_t>(weapon.pool)] -= cost;
    }

    return FireResult::Fired;
}

}  // namespace skynet::weapons
