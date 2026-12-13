#include "gameplay/weapons/weapon_data.h"

#include <algorithm>
#include <utility>

#include "data/game_tables.h"

namespace skynet::weapons {

using skynet::data::GameTables;
using skynet::formats::GameKind;

AmmoRecord::AmmoRecord(int index_, AmmoFamily family_, std::string model_,
                       int sprite_, int impact_bank_, int damage_,
                       int effect_size_, int life_ticks_, int fire_sound_,
                       int impact_sound_, int reach_, int flags_, int pieces_,
                       int piece_type_)
    : index(index_),
      family(family_),
      model(std::move(model_)),
      sprite(sprite_),
      impact_bank(impact_bank_),
      damage(damage_),
      effect_size(effect_size_),
      life_ticks(life_ticks_),
      fire_sound(fire_sound_),
      impact_sound(impact_sound_),
      reach(reach_),
      flags(flags_),
      pieces(pieces_),
      piece_type(piece_type_) {}

WeaponRecord::WeaponRecord(int index_, std::string name_, int ammo_type_,
                           int speed_, int lift_, int rate_, int muzzle_x_,
                           int muzzle_y_, int muzzle_z_, int fire_sound_,
                           int pool_, int cost_, int select_sound_,
                           int dry_sound_, int flags_, int view_x_)
    : index(index_),
      name(std::move(name_)),
      ammo_type(ammo_type_),
      speed(speed_),
      lift(lift_),
      rate(rate_),
      muzzle_x(muzzle_x_),
      muzzle_y(muzzle_y_),
      muzzle_z(muzzle_z_),
      fire_sound(fire_sound_),
      pool(pool_),
      cost(cost_),
      select_sound(select_sound_),
      dry_sound(dry_sound_),
      flags(flags_),
      view_x(view_x_) {}

const std::array<const char*, WeaponTable::weapon_count>& WeaponTable::names() {
    static const std::array<const char*, weapon_count> k_names{
        "PIPE",
        "UZI",
        "ASSAULT RIFLE",
        "MACHINE GUN",
        "SHOTGUN",
        "GRENADE LAUNCHER",
        "ROCKET LAUNCHER",
        "LASER RIFLE",
        "LASER CANNON",
        "PLASMA PISTOL",
        "PLASMA RIFLE",
        "PLASMA CANNON",
        "SUPER UZI",
        "MOTION DETECTOR",
        "PIPE BOMB",
        "MOLOTOV",
        "GRENADE",
        "THROWN 17",
        "CANISTER BOMB",
        "SATCHEL",
        "HK PLASMA",
        "HK PLASMA",
        "HK ROCKETS",
        "HK ROCKETS",
        "JEEP LASER",
        "JEEP ROCKETS",
    };
    return k_names;
}

WeaponTable::WeaponTable(std::vector<WeaponRecord> weapons_,
                         std::vector<AmmoRecord> ammo_,
                         std::vector<PoolRecord> pools_,
                         std::vector<int> start, std::string source_)
    : weapons(std::move(weapons_)),
      ammo(std::move(ammo_)),
      pools(std::move(pools_)),
      start_list(std::move(start)),
      source(std::move(source_)) {}

const AmmoRecord* WeaponTable::ammo_of(const WeaponRecord& weapon) const {
    if (weapon.ammo_type < 0 ||
        weapon.ammo_type >= static_cast<int>(ammo.size())) {
        return nullptr;
    }
    return &ammo[static_cast<std::size_t>(weapon.ammo_type)];
}

int WeaponTable::fire_sound_of(const WeaponRecord& weapon) const {
    if (weapon.fire_sound >= 0) {
        return weapon.fire_sound;
    }
    const AmmoRecord* type = ammo_of(weapon);
    return type != nullptr ? type->fire_sound : -1;
}

WeaponTable WeaponTable::with_start_list(std::vector<int> start) const {
    return WeaponTable(weapons, ammo, pools, std::move(start), source);
}

WeaponTable WeaponTable::for_game(GameKind game) {
    const auto weapon_rows = GameTables::weapons();
    const auto ammo_rows = GameTables::ammo();
    const auto pool_rows = GameTables::pools();
    const auto starts = GameTables::start_lists();

    std::vector<WeaponRecord> weapon_records;
    weapon_records.reserve(weapon_rows->size());
    for (const data::WeaponRow& row : *weapon_rows) {
        std::string name;
        if (row.index >= 0 &&
            row.index < static_cast<int>(names().size())) {
            name = names()[static_cast<std::size_t>(row.index)];
        } else {
            name = "WEAPON " + std::to_string(row.index);
        }
        weapon_records.emplace_back(
            row.index, std::move(name), row.ammo, row.speed, row.lift, row.rate,
            row.muzzle_x, row.muzzle_y, row.muzzle_z, row.fire_sound, row.pool,
            row.cost, row.select_sound, row.dry_sound, row.flags, row.view_x);
        weapon_records.back().recoil = row.recoil;
    }

    std::vector<AmmoRecord> ammo_records;
    ammo_records.reserve(ammo_rows->size());
    for (const data::AmmoRow& row : *ammo_rows) {
        AmmoFamily family = AmmoFamily::Hitscan;
        if (row.family == "gravity") {
            family = AmmoFamily::Gravity;
        } else if (row.family == "bolt") {
            family = AmmoFamily::Bolt;
        }
        // `look` is a model pointer for bolts; otherwise it is the in-flight
        // sprite (bank << 7 | record).
        const int sprite =
            row.look > 0x10000 && row.look < 0x40000 ? -1 : row.look;
        const int impact_bank = row.effect > 0 ? row.effect >> 7 : -1;
        ammo_records.emplace_back(row.index, family, row.model, sprite,
                                  impact_bank, row.damage, row.size, row.life,
                                  row.fire_sound, row.impact_sound, row.reach,
                                  row.flags, row.pieces, row.piece_type);
    }

    std::vector<PoolRecord> pool_records;
    pool_records.reserve(pool_rows->size());
    for (const data::PoolRow& row : *pool_rows) {
        pool_records.push_back(PoolRecord{row.initial, row.max});
    }

    std::vector<int> start;
    if (game == GameKind::FutureShock) {
        start = starts->future_shock;
    } else {
        // SkyNET's list and the scanner, each record once (C#'s Distinct).
        std::vector<int> listed = starts->sky_net;
        listed.push_back(motion_detector);
        for (const int record : listed) {
            if (std::find(start.begin(), start.end(), record) == start.end()) {
                start.push_back(record);
            }
        }
    }
    return WeaponTable(std::move(weapon_records), std::move(ammo_records),
                       std::move(pool_records), start,
                       GameTables::source_of(data::table_names::weapons));
}

WeaponTable WeaponTable::shipped() {
    return for_game(GameKind::SkyNet);
}

WeaponTable WeaponTable::load(const formats::GameData& data) {
    return for_game(data.game());
}

}  // namespace skynet::weapons
