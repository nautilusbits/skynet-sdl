#pragma once

// Port of SkyNet.Data/TableRows.cs: one table file in assets/tables (a header
// naming the table, where it lies in the source program and which program and
// tool wrote it, then the rows) and the row types of the tables. docs/formats/
// exe-tables.md describes each table.

#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace skynet::data {

/// One table file: its header and rows.
template <typename T>
struct TableFile {
    std::string table;
    std::string address;
    std::string source;
    std::string source_md5;
    std::string tool;
    T rows;
};

/// One ammo-type row (v1.01 0x40828, 25 x 0x32 bytes). `family` is named from
/// the callback at +0x00 ("hitscan", "gravity", "bolt"); `model` is the .3D a
/// bolt draws when `look` (+0x04) is a pointer to a model handle, else `look` is
/// the in-flight sprite (bank << 7 | record). `effect` (+0x08) is the impact
/// effect sprite (bank << 7). Then damage +0x0c (negative = blast), size +0x10,
/// life +0x18, fire sound +0x1c, impact sound +0x20, melee reach +0x24, flags
/// u16 +0x28, pieces u16 +0x2a, piece type u16 +0x2e.
struct AmmoRow {
    int index = 0;
    std::uint32_t callback = 0;
    std::string family;
    std::string model;
    int look = 0;
    int effect = 0;
    int damage = 0;
    int size = 0;
    int life = 0;
    int fire_sound = 0;
    int impact_sound = 0;
    int reach = 0;
    int flags = 0;
    int pieces = 0;
    int piece_type = 0;

    bool operator==(const AmmoRow& other) const {
        return std::tie(index, callback, family, model, look, effect, damage,
                        size, life, fire_sound, impact_sound, reach, flags,
                        pieces, piece_type) ==
               std::tie(other.index, other.callback, other.family,
                        other.model, other.look, other.effect, other.damage,
                        other.size, other.life, other.fire_sound,
                        other.impact_sound, other.reach, other.flags,
                        other.pieces, other.piece_type);
    }
};

/// One weapon row (v1.01 0x43714, 26 x 0x60 bytes): view X +0x00, ammo type
/// +0x14, speed +0x18, lift +0x1c, rate +0x24, muzzle +0x30/+0x34/+0x38, fire
/// sound +0x48, pool +0x4c, cost +0x50, select sound +0x54, dry sound +0x58,
/// flags +0x5c.
struct WeaponRow {
    int index = 0;
    int view_x = 0;
    int ammo = 0;
    int speed = 0;
    int lift = 0;
    int rate = 0;
    int muzzle_x = 0;
    int muzzle_y = 0;
    int muzzle_z = 0;
    int fire_sound = 0;
    int pool = 0;
    int cost = 0;
    int select_sound = 0;
    int dry_sound = 0;
    int flags = 0;
    /// +0x20: the view's kick on firing (0x12621e); 0 when a file has none.
    int recoil = 0;

    bool operator==(const WeaponRow& other) const {
        return std::tie(index, view_x, ammo, speed, lift, rate, muzzle_x,
                        muzzle_y, muzzle_z, fire_sound, pool, cost,
                        select_sound, dry_sound, flags, recoil) ==
               std::tie(other.index, other.view_x, other.ammo, other.speed,
                        other.lift, other.rate, other.muzzle_x, other.muzzle_y,
                        other.muzzle_z, other.fire_sound, other.pool,
                        other.cost, other.select_sound, other.dry_sound,
                        other.flags, other.recoil);
    }
};

/// One ammo pool {current, initial, max} (v1.01 0x440ec, 13 x 12 bytes).
struct PoolRow {
    int index = 0;
    int current = 0;
    int initial = 0;
    int max = 0;

    bool operator==(const PoolRow& other) const {
        return std::tie(index, current, initial, max) ==
               std::tie(other.index, other.current, other.initial, other.max);
    }
};

/// The campaign start lists (v1.01 0x4356c SkyNET, 0x43538 Future Shock;
/// dwords ended by -1).
struct StartLists {
    std::vector<int> sky_net;
    std::vector<int> future_shock;

    bool operator==(const StartLists& other) const {
        return sky_net == other.sky_net && future_shock == other.future_shock;
    }
};

/// One impact-piece type (v1.01 0x3844b, 24 bytes, ended by type -1).
struct PieceRow {
    int type = 0;
    int sprite = 0;
    int life = 0;
    int speed = 0;
    int spread = 0;
    int flags = 0;

    bool operator==(const PieceRow& other) const {
        return std::tie(type, sprite, life, speed, spread, flags) ==
               std::tie(other.type, other.sprite, other.life, other.speed,
                        other.spread, other.flags);
    }
};

/// One destruction row (v1.01 0x424d6, 140 x 14 bytes {u16 effect[4], i16
/// spread, i16 drop list, i16 sound}).
struct DestructionRow {
    int index = 0;
    std::vector<int> effects;
    int spread = 0;
    int drop_list = 0;
    int sound = 0;

    bool operator==(const DestructionRow& other) const {
        return std::tie(index, effects, spread, drop_list, sound) ==
               std::tie(other.index, other.effects, other.spread,
                        other.drop_list, other.sound);
    }
};

/// One drop list (v1.01 0x42c7e: 10 pointers to {i32 count, u16 sprite[count]});
/// sprite 0 = nothing.
struct DropListRow {
    int index = 0;
    std::vector<int> sprites;

    bool operator==(const DropListRow& other) const {
        return index == other.index && sprites == other.sprites;
    }
};

/// The "YOU ENTERED" line: the prefix (v1.01 0x35d00) and the rows {i16 map,
/// char name[36]} (0x53d00).
struct LocationRow {
    int map = 0;
    std::string name;

    bool operator==(const LocationRow& other) const {
        return map == other.map && name == other.name;
    }
};

struct LocationTable {
    std::string prefix;
    std::vector<LocationRow> rows;

    bool operator==(const LocationTable& other) const {
        return prefix == other.prefix && rows == other.rows;
    }
};

/// The enemy count of each mission's statistics row (v1.01 0x53520 SkyNET,
/// 0x53400 Future Shock; +8 of 16-byte rows).
struct MissionEnemies {
    std::vector<int> sky_net;
    std::vector<int> future_shock;

    bool operator==(const MissionEnemies& other) const {
        return sky_net == other.sky_net && future_shock == other.future_shock;
    }
};

/// One pickup item (SKYNET.EXE v1.01 0x35800; docs/game-logic/pickups.md): the
/// sprite (bank << 7 | record), the ammo pool and amount (pool -1 none), the
/// heal percentage, armour in 1/65536 of the bar, the weapon granted and
/// selected (-1 none) and the STRINGS.PRS key of its "PICKED UP" line.
struct ItemRow {
    int sprite = 0;
    int pool = 0;
    int amount = 0;
    int heal = 0;
    int armour = 0;
    int weapon = 0;
    std::string message;

    bool operator==(const ItemRow& other) const {
        return std::tie(sprite, pool, amount, heal, armour, weapon, message) ==
               std::tie(other.sprite, other.pool, other.amount, other.heal,
                        other.armour, other.weapon, other.message);
    }
};

/// One DIFFICULTY setting's multipliers (0x5c510 rows 1, 4, 7): "low", "medium"
/// or "high".
struct DifficultyRow {
    std::string level;
    double enemy_fire = 0.0;
    double damage_to_enemy = 0.0;
    double damage_to_player = 0.0;
    double armour_regen = 0.0;

    bool operator==(const DifficultyRow& other) const {
        return std::tie(level, enemy_fire, damage_to_enemy, damage_to_player,
                        armour_regen) ==
               std::tie(other.level, other.enemy_fire, other.damage_to_enemy,
                        other.damage_to_player, other.armour_regen);
    }
};

/// A sprite drawn as a glTF model in the enhanced look (a mod rule, not in
/// SKYNET.EXE): the sprite "BANK/RECORD" ("214/007"), the model file in the
/// mod's models/ ("medkit.glb"), world units per glTF unit (0: fit to the
/// sprite's height), the yaw (degrees), the spin (degrees a second), the bob's
/// amplitude and the lift (world units).
struct SpriteModelRow {
    std::string sprite;
    std::string model;
    double scale = 0.0;
    double yaw = 0.0;
    double spin = 0.0;
    double bob = 0.0;
    double offset_y = 0.0;

    bool operator==(const SpriteModelRow& other) const {
        return std::tie(sprite, model, scale, yaw, spin, bob, offset_y) ==
               std::tie(other.sprite, other.model, other.scale, other.yaw,
                        other.spin, other.bob, other.offset_y);
    }
};

/// How a sample plays (a mod rule, not in SKYNET.EXE): the sample's name
/// without extension ("EXPLO1" for EXPLO1.RAW), a gain multiplier (0-2), the
/// audible distance of a placed sound in world units (0: the game's own), a
/// pitch multiplier, the voice-stealing priority (higher keeps its voice) and
/// whether a sound the game loops loops (false: once per approach). A sample
/// without a row plays as default(), which is the game without the table.
struct SoundEventRow {
    static constexpr double max_volume = 2.0;
    static constexpr double min_pitch = 0.25;
    static constexpr double max_pitch = 4.0;

    std::string sample;
    double volume = 1.0;
    double range = 0.0;
    double pitch = 1.0;
    int priority = 0;
    bool loop = true;

    bool operator==(const SoundEventRow& other) const {
        return std::tie(sample, volume, range, pitch, priority, loop) ==
               std::tie(other.sample, other.volume, other.range, other.pitch,
                        other.priority, other.loop);
    }

    /// The row that changes nothing.
    static SoundEventRow make_default(std::string sample);

    /// The table's key of a sample name: "explo1.raw" -> "EXPLO1".
    static std::string key_of(std::string_view sample);
};

/// How one enhanced-look effect draws (a mod rule, not in SKYNET.EXE): the
/// effect's name ("fire", "smoke", "explosion"...), its particles at PARTICLES
/// LOW and HIGH, its life (seconds), then multipliers over the game's own shape
/// (1: as the game draws it): size, speed, rise, spread, gravity, intensity
/// (brightness or cover) and flicker; and a colour filter (0-1 a channel,
/// 1 1 1: the game's colours).
struct EffectRow {
    /// The most particles a row may ask for at a level.
    static constexpr int max_count = 1024;

    std::string effect;
    int low = 0;
    int high = 0;
    double life = 0.0;
    double size = 0.0;
    double speed = 0.0;
    double rise = 0.0;
    double spread = 0.0;
    double gravity = 0.0;
    double intensity = 0.0;
    double flicker = 0.0;
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;

    bool operator==(const EffectRow& other) const {
        return std::tie(effect, low, high, life, size, speed, rise, spread,
                        gravity, intensity, flicker, r, g, b) ==
               std::tie(other.effect, other.low, other.high, other.life,
                        other.size, other.speed, other.rise, other.spread,
                        other.gravity, other.intensity, other.flicker,
                        other.r, other.g, other.b);
    }
};

/// A dusk map's sky in the enhanced look (a mod rule, not in SKYNET.EXE): its
/// map (a decade's first map covers the decade; an exact map's row wins), the
/// gradient's colours (sRGB 0-1) at the horizon, a little over it and at the
/// zenith, the glow's colour, how high its centre stands and its half width
/// (degrees), the cloud deck's cover (0-1) and its colour.
struct SkyRow {
    int map = 0;
    double horizon_r = 0.0;
    double horizon_g = 0.0;
    double horizon_b = 0.0;
    double low_r = 0.0;
    double low_g = 0.0;
    double low_b = 0.0;
    double zenith_r = 0.0;
    double zenith_g = 0.0;
    double zenith_b = 0.0;
    double glow_r = 0.0;
    double glow_g = 0.0;
    double glow_b = 0.0;
    double sun_elevation = 0.0;
    double glow_width = 0.0;
    double cover = 0.0;
    double cloud_r = 0.0;
    double cloud_g = 0.0;
    double cloud_b = 0.0;

    bool operator==(const SkyRow& other) const {
        return std::tie(map, horizon_r, horizon_g, horizon_b, low_r, low_g,
                        low_b, zenith_r, zenith_g, zenith_b, glow_r, glow_g,
                        glow_b, sun_elevation, glow_width, cover, cloud_r,
                        cloud_g, cloud_b) ==
               std::tie(other.map, other.horizon_r, other.horizon_g,
                        other.horizon_b, other.low_r, other.low_g, other.low_b,
                        other.zenith_r, other.zenith_g, other.zenith_b,
                        other.glow_r, other.glow_g, other.glow_b,
                        other.sun_elevation, other.glow_width, other.cover,
                        other.cloud_r, other.cloud_g, other.cloud_b);
    }
};

/// A night map's sky in the enhanced look (a mod rule): its map (a decade's
/// first covers the decade; an exact map's row wins), the stars (a multiple of
/// the default count, 0-4), their brightness (0-4), the Milky Way's strength
/// (0-4), the night clouds' cover (0-1) and sRGB colour (0-1), the moon's halo
/// (0-4).
struct NightSkyRow {
    int map = 0;
    double stars = 0.0;
    double star_brightness = 0.0;
    double milky_way = 0.0;
    double cover = 0.0;
    double cloud_r = 0.0;
    double cloud_g = 0.0;
    double cloud_b = 0.0;
    double moon_glow = 0.0;

    bool operator==(const NightSkyRow& other) const {
        return std::tie(map, stars, star_brightness, milky_way, cover,
                        cloud_r, cloud_g, cloud_b, moon_glow) ==
               std::tie(other.map, other.stars, other.star_brightness,
                        other.milky_way, other.cover, other.cloud_r,
                        other.cloud_g, other.cloud_b, other.moon_glow);
    }
};

/// The table files, by name (assets/tables/<name>.json).
namespace table_names {

/// Tables without a shipped file: the game's defaults in code are what a mod's
/// file lies over.
inline constexpr const char* items = "items";
inline constexpr const char* difficulty = "difficulty";
inline constexpr const char* sprite_models = "sprite_models";
inline constexpr const char* sounds = "sounds";
inline constexpr const char* effects = "effects";
inline constexpr const char* skies = "skies";
inline constexpr const char* night_skies = "night_skies";

inline constexpr const char* enemy_types = "enemy_types";
inline constexpr const char* ais_ops = "ais_ops";
inline constexpr const char* ais_anims = "ais_anims";
inline constexpr const char* ammo = "ammo_types";
inline constexpr const char* weapons = "weapons";
inline constexpr const char* pools = "ammo_pools";
inline constexpr const char* start_lists = "start_weapons";
inline constexpr const char* pieces = "impact_pieces";
inline constexpr const char* destruction = "destruction";
inline constexpr const char* drop_lists = "drop_lists";
inline constexpr const char* locations = "location_names";
inline constexpr const char* mission_enemies = "mission_enemies";

/// The shipped tables, in load order.
inline constexpr const char* all[] = {
    enemy_types, ais_ops,   ais_anims,     ammo,     weapons,
    pools,       start_lists, pieces,      destruction, drop_lists,
    locations,   mission_enemies,
};

}  // namespace table_names

}  // namespace skynet::data
