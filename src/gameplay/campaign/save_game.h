#pragma once

// Port of SkyNet.Game/Campaign/SaveGame.cs: the port's own save (DOS's format
// is not decoded), a Player.Session capture/load. The binary layout is
// little-endian and versioned; SaveFile reads formats 1..8 (what a later format
// added is absent from an older save) and SaveSlots keeps ten of them beside the
// settings.

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/bytes.h"
#include "formats/game_data.h"
#include "world/behaviour/behaviour_snapshot.h"
#include "world/behaviour/mission_progress.h"
#include "world/dropped_sprite.h"
#include "gameplay/campaign/mission_stats.h"
#include "assets/missions/mission_table.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/player_trail.h"
#include "gameplay/weapons/inventory.h"

namespace skynet::campaign {

/// An ambient loop running on a map when it was left, started again on
/// re-entry.
struct SavedLoop {
    int source = 0;
    int sound = 0;
    retroeng::Vec3 at{};

    bool operator==(const SavedLoop& other) const {
        return source == other.source && sound == other.sound &&
               at == other.at;
    }
};

/// A robot's shot-off segments on a map: its id (as SavedMap::dead) and a bit
/// per segment, depth first.
struct SavedShotOff {
    int robot = 0;
    std::uint64_t gone = 0;

    bool operator==(const SavedShotOff& other) const {
        return robot == other.robot && gone == other.gone;
    }
};

/// One visited map of the mission: its behaviour, the pickups taken, the
/// robots killed (by marker or spawn-sprite offset), its running loops and
/// (format 3) what destroyed records left lying there with the next drop's id;
/// (format 6) the mission file's instance id it is kept under (null in an older
/// save: the instance the mission file gives `map`).
struct SavedMap {
    int map = 0;
    behaviour::BehaviourSnapshot behaviour;
    std::vector<int> taken;
    std::vector<int> dead;
    std::vector<SavedLoop> loops;
    std::vector<DroppedSprite> drops;
    int next_drop = -1;
    std::optional<std::string> instance;
    /// (format 10) the robots here with segments shot off (issue #58).
    std::vector<SavedShotOff> shot_off;

    bool operator==(const SavedMap& other) const {
        return map == other.map && behaviour == other.behaviour &&
               taken == other.taken && dead == other.dead &&
               loops == other.loops && drops == other.drops &&
               next_drop == other.next_drop && instance == other.instance &&
               shot_off == other.shot_off;
    }
};

/// The player's ride in a save (format 2): the mode, the hull's points, the
/// jeep's speed, heading and turret, the vehicle energy pool and the body's
/// height (the HK's altitude: a level entry would raise it again).
struct SavedVehicle {
    missions::PlayerMode mode = missions::PlayerMode::Foot;
    float hull = 0.0f;
    float speed = 0.0f;
    float car_yaw = 0.0f;
    float aim_yaw = 0.0f;
    float aim_pitch = 0.0f;
    int energy = 0;
    float altitude = 0.0f;

    bool operator==(const SavedVehicle& other) const {
        return mode == other.mode && hull == other.hull &&
               speed == other.speed && car_yaw == other.car_yaw &&
               aim_yaw == other.aim_yaw && aim_pitch == other.aim_pitch &&
               energy == other.energy && altitude == other.altitude;
    }
};

/// The vehicle layer as a save sees it (the session's Ride): what to keep, and
/// putting it back once the loaded map has been entered.
class VehicleSaver {
public:
    virtual ~VehicleSaver() = default;

    /// The ride as it stands; nullopt on foot.
    virtual std::optional<SavedVehicle> save() = 0;

    /// Climbs back into `saved` (called after the map is entered).
    virtual void restore(const SavedVehicle& saved) = 0;
};

/// A saved game (`GameSession::capture()` / `GameSession::load()`). `mission`
/// 0 is a loose map (no mission). `complete_in` is the wait left before MISSION
/// COMPLETE when the counter has run out but the banner has not come up yet.
/// `ride` is nullopt on foot and in a format-1 save (the vehicle then comes
/// from the mission table, a fresh ride). `stats` is nullopt in a format-1 or 2
/// save (the mission's row starts afresh).
struct SaveGame {
    formats::GameKind game = formats::GameKind::None;
    int mission = 0;
    int map = 0;
    int previous_map = 0;
    retroeng::Vec3 feet{};
    float yaw = 0.0f;
    float pitch = 0.0f;
    bool noclip = false;
    missions::PlayerMode vehicle = missions::PlayerMode::Foot;
    float health = 0.0f;
    float armour = 0.0f;
    weapons::InventoryState kit;
    weapons::InventoryState start_kit;
    float start_health = 0.0f;
    float start_armour = 0.0f;
    behaviour::ProgressSnapshot progress;
    std::optional<float> complete_in;
    std::vector<SavedMap> maps;
    std::vector<enemies::RobotSnapshot> robots;
    /// A DateTime's ticks (100 ns since 0001-01-01), as DOS's clock reads.
    std::int64_t saved = 0;
    std::optional<SavedVehicle> ride;

    /// The STATISTICS counters (format 3).
    std::optional<SavedStats> stats;

    /// The player's name and call sign from the new-game dialog (format 4);
    /// nullopt in an older save (the session keeps the ones it has).
    std::optional<Pilot> pilot;

    /// The mission file's instance being played and the one before it (format
    /// 6); nullopt in an older save (the instances the mission file gives
    /// `map` and `previous_map`).
    std::optional<std::string> instance;
    std::optional<std::string> previous_instance;

    /// The simulation generator's state (format 7): a loaded game draws the
    /// numbers the saved one would have; nullopt in an older save (the
    /// session's generator goes on from where it stands).
    std::optional<std::uint64_t> random_state;

    /// The automap's seen set on the current map (format 9): its map records'
    /// file offsets; empty in an older save (nothing seen yet).
    std::vector<int> seen;

    /// The soldier's trail the hovers follow and the robots' clock (format
    /// 11); nullopt in an older save (filled again where he stands).
    std::optional<enemies::SavedTrail> trail;

    /// The LOAD/SAVE bar's text, DOS-style: the mission and map, then the date
    /// and time.
    std::string label() const;

    bool operator==(const SaveGame& other) const;
    bool operator!=(const SaveGame& other) const { return !(*this == other); }

private:
    /// The mission's place in the campaign; its number when the table has none.
    int ordinal() const;
};

/// DateTime ticks at the Unix epoch (1970-01-01T00:00:00).
inline constexpr std::int64_t unix_epoch_ticks = 621355968000000000LL;
inline constexpr std::int64_t ticks_per_second = 10000000LL;

/// Seconds since 1970-01-01T00:00:00 of a DateTime ticks value.
std::int64_t unix_seconds_of(std::int64_t ticks);

/// A DateTime ticks value from Unix seconds.
std::int64_t ticks_of_unix_seconds(std::int64_t seconds);

/// A save file that cannot be read: not a save, damaged, or from another
/// format version.
class SaveFormatException : public std::runtime_error {
public:
    explicit SaveFormatException(const std::string& message)
        : std::runtime_error(message) {}
};

/// The binary save format, little-endian:
/// <code>
///   "SKYNETCS"            8 bytes, the magic
///   u16 version           SaveFile::version (or 1, read without the ride)
///   string label          the slot bar's text (read alone by the LOAD screen)
///   i32 bodyLength, u64 FNV-1a hash of the body, then the body
/// </code>
/// The body holds the SaveGame fields in declaration order: strings and arrays
/// are length-prefixed (i32), vectors are three f32, a nullable is a flag byte
/// and the value; format 2 appends the ride; format 3 adds each map's drops
/// after its loops and appends the statistics; format 4 appends the pilot;
/// format 5 adds each map's turned wall switches; format 6 adds each map's
/// instance id and appends the current and previous instance ids; format 7
/// appends the simulation generator's state; format 8 appends each robot's
/// perception state; format 9 appends the automap's seen set; format 10 adds
/// each map's robots with segments shot off after its instance id (a list of
/// {i32 id, u64 bits}) and appends each robot's segments (a list, in the
/// robots' order, of {a list of f32 hit points, empty while all are whole;
/// u64 the shot-off bits; a list of u8 looks}); format 11 appends the
/// soldier's trail (a flag byte, then f64 clock, i32 head, the stamps as i32s
/// and the points as vectors) and each robot's trail point {i32 index, i32
/// stamp}; format 12 appends each robot's IMPROVED memory (a flag byte, then
/// RobotMemory's fields; an optional vector is a flag byte and the vector);
/// format 13 appends each robot's alert (a flag byte, then u8 state, f32
/// timer, the post as an optional vector and the spot); format 14 appends
/// each robot's fight (a flag byte, then RobotCombat's fields); format 15
/// appends each robot's search (a flag byte, then RobotSearch's fields).
/// The retired overheat flag keeps its byte (always 0).
class SaveFile {
public:
    /// 1: the first format; 2: the ride appended; 3: the maps' drops and the
    /// statistics; 4: the pilot's name and call sign; 5: the wall switches
    /// turned to their ON face; 6: maps kept per mission-file instance; 7: the
    /// simulation generator's state; 8: the robots' perception counter and last
    /// answer; 9: the automap's seen set; 10: the robots' segments (issue #58);
    /// 11: the soldier's trail and the robots' places on it; 12: IMPROVED's
    /// memory; 13: IMPROVED's alert state; 14: IMPROVED's fight; 15:
    /// IMPROVED's search.
    static constexpr int version = 15;
    /// The oldest format still read.
    static constexpr int oldest_version = 1;

    static std::vector<std::uint8_t> write(const SaveGame& save);
    /// The save in an older format `version` (what that format cannot hold
    /// is left out): how files of earlier builds look, for tests.
    static std::vector<std::uint8_t> write(const SaveGame& save, int version);

    /// The save in `bytes`; SaveFormatException when it is not one, is damaged
    /// or has another version.
    static SaveGame read(formats::ByteSpan bytes);

    /// The slot bar's text of the save in `bytes`; nullopt when it is not one
    /// this build reads.
    static std::optional<std::string> read_label(formats::ByteSpan bytes);
};

/// The ten LOAD/SAVE slots on disk: `slotN.sav` (N = 0..9) in `folder`
/// (SaveSlots::default_folder: beside the settings, Future Shock's under
/// `saves/shock`), apart from the Godot port's saves, which this never reads or
/// writes. A write goes through a temporary file, so a crash leaves the old
/// save.
class SaveSlots {
public:
    static constexpr int count = 10;
    /// F6 / F7 (the Godot port's quicksave slot: the first LOAD bar).
    static constexpr int quick_slot = 0;

    explicit SaveSlots(std::string folder);

    const std::string& folder() const { return folder_; }

    /// The slots of `game`: saves beside the game (Future Shock's in
    /// saves/shock).
    static std::string default_folder(formats::GameKind game);

    std::string path_of(int slot) const;

    /// The slot's bar text; nullopt when it is empty or not a save this build
    /// reads.
    std::optional<std::string> label(int slot) const;

    /// Writes `save` to the slot; nullopt on success, else why it failed.
    std::optional<std::string> write(int slot, const SaveGame& save);

    /// The save in the slot; throws SaveFormatException when it is empty,
    /// unreadable or refused.
    SaveGame read(int slot) const;

private:
    std::string folder_;
};

}  // namespace skynet::campaign
