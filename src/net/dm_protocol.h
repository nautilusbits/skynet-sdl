#pragma once

// Port of the shared part of SkyNet.Game/Net/DmProtocol.cs: the deathmatch
// classes and their rules, the message ids, and the constants and helpers the
// settings, the menus and the server all read (version, ports, the pose flags,
// the world bound and the text cleaning). The wire encodings (hello, roster,
// pickups, level state, vehicles) join with the rest of the Net port.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/net/master/master_protocol.h"
#include "retroeng/net/net_reader.h"
#include "retroeng/net/net_writer.h"
#include "formats/bytes.h"
#include "formats/game_data.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

// The wire encodings below take and return the roster's records; dm_state.h
// defines them and includes this header.
struct DmSettings;
struct DmPlayer;
struct DmPickup;
struct DmVehicle;

using retroeng::Vec3;

/// The two deathmatch classes (net_game.gd CLASS_*). DOS's NETMENU1 picks one
/// of thirteen avatars; avatars 7 (AVTRMNTR) and 13 (AVFEMALE) are machines
/// (SKYNET.EXE v1.01 0x134a39): the TERMINATOR here.
enum class DmClass : std::uint8_t { Human = 0, Terminator = 1 };

/// The GOAL of a deathmatch (SkyNet.Game/Net/DmState.cs): the limit the arena
/// or the host's screen names counts.
enum class DmGoal : std::uint8_t {
    /// The leader's points reach the limit.
    Points = 0,
    /// The leader's kills reach the limit.
    Kills = 1,
    /// Somebody has died the limit's number of times.
    Lives = 2,
    /// The limit's minutes have run.
    Time = 3,
};

/// The host's CLASSES (the owner's rule, 2026-10-11): how the two classes
/// differ. Both give every avatar DOS's 150-point bar (SKYNET.EXE v1.01
/// 0x122348) and take the motion detector from the machine, which sees in red
/// through SKYNTTRM.COL with FUN_00132b00's marks (0x134a39).
enum class DmClassRules : std::uint8_t {
    /// SKYNET.EXE as it is: the machine runs at the soldier's pace.
    Dos = 0,
    /// The port's default: the machine runs at balanced_machine_speed of the
    /// pace, the price of seeing through walls.
    Balanced = 1,
};

/// Message ids. Client -> server below 64, server -> client from 64. The kick
/// is not a message: the server closes the connection with the reason as the
/// disconnect payload.
namespace DmMsg {
// client -> server
inline constexpr std::uint8_t hello = 1;
inline constexpr std::uint8_t level_ready = 2;
inline constexpr std::uint8_t pose = 3;
inline constexpr std::uint8_t fire = 4;
inline constexpr std::uint8_t hit = 5;
inline constexpr std::uint8_t pickup = 6;
inline constexpr std::uint8_t chat = 7;
inline constexpr std::uint8_t set_class = 8;
/// The use key or a shot on a level record (step 8): an intent for the
/// server's level.
inline constexpr std::uint8_t level_intent = 9;
/// Step 9: the use key on a parked vehicle (its key): a seat, if the server
/// agrees.
inline constexpr std::uint8_t vehicle_enter = 10;
/// Step 9: the driver climbs out (where the vehicle stays, its heading).
inline constexpr std::uint8_t vehicle_leave = 11;
/// Protocol 5: the answer to challenge (has a password, HMAC proof).
inline constexpr std::uint8_t auth = 12;

// server -> client
inline constexpr std::uint8_t welcome = 64;
inline constexpr std::uint8_t player_add = 65;
inline constexpr std::uint8_t player_remove = 66;
inline constexpr std::uint8_t pose_of = 67;
inline constexpr std::uint8_t fire_of = 68;
inline constexpr std::uint8_t health = 69;
inline constexpr std::uint8_t died = 70;
inline constexpr std::uint8_t respawn = 71;
inline constexpr std::uint8_t pickup_taken = 72;
inline constexpr std::uint8_t pickup_spawn = 73;
inline constexpr std::uint8_t pickup_add = 74;
inline constexpr std::uint8_t chat_of = 75;
inline constexpr std::uint8_t time = 76;
inline constexpr std::uint8_t match_over = 77;
inline constexpr std::uint8_t restart = 78;
inline constexpr std::uint8_t class_of = 79;
/// The level's state (step 8): a joiner's overlay or a delta (LevelUpdate).
inline constexpr std::uint8_t level_state = 80;
/// Step 9: one vehicle's whole state and why it went out (DmVehicleEvent).
inline constexpr std::uint8_t vehicle_state = 81;
/// Protocol 5: the server wants a password: a fresh nonce to prove it with
/// (auth).
inline constexpr std::uint8_t challenge = 82;
}  // namespace DmMsg

/// The deathmatch wire protocol, after the Godot port's net_game.gd (its RPCs
/// become messages here): the constants, the hello, and the shared encodings of
/// settings, roster and pickups. Not wire-compatible with the Godot port (ENet
/// + Godot RPCs there, the engine's UDP transport here).
class DmProtocol {
public:
    /// Bumped whenever a message changes; a mismatched hello is kicked with
    /// the reason. 7: the avatar (DmAvatarTable, its index 0..12) in the
    /// hello, the roster, the class change and set_class. 8: flag_scanner in
    /// the poses. 9: the weapon in hand in the poses (weapon_bits).
    static constexpr int version = 9;
    /// LiteNetLib's connection key: other programs on the port are turned away.
    static constexpr const char* app_key = "SKYNET-DM";

    static constexpr int default_port = 27015;
    static constexpr int discovery_port = 27016;

    /// The LAN browser's query and reply both start with this.
    static constexpr const char* discovery_magic = "SKYNET_DISCOVER_1";

    static constexpr int max_peers = 16;
    static constexpr double pose_hz = 20.0;
    static constexpr double respawn_delay = 3.0;
    /// A taken item of a replenished arena is back after 1400 ticks of the
    /// 70 Hz clock (SKYNET.EXE v1.01 0x11c4a5: `taken at <= clock - 0x578`):
    /// 20 s.
    static constexpr double pickup_respawn = 0x578 / 70.0;

    /// A deathmatch player's bar: SKYNET.EXE v1.01 0x122348 sets the damage a
    /// soldier takes before he dies ([0x38dd0], 8.8 points) to 0x9600 = 150 in
    /// a network game ([0x30a50] bit 0x40000) instead of the campaign's
    /// 0x3e800 = 1000, the same for all thirteen avatars.
    static constexpr float dos_health = 150.0f;

    /// BALANCED's TERMINATOR pace: 0.9 of the soldier's walk and run (the
    /// owner's penalty for seeing through walls). DOS's machine avatars run at
    /// the soldier's speed.
    static constexpr float balanced_machine_speed = 0.9f;

    /// The class's pace under `rules`: 1 but for BALANCED's TERMINATOR.
    static float speed_factor(DmClass cls, DmClassRules rules) {
        return cls == DmClass::Terminator && rules == DmClassRules::Balanced
                   ? balanced_machine_speed
                   : 1.0f;
    }

    /// CLASSES' name in the menus, server.json and the command line (DOS,
    /// BALANCED).
    static std::string rules_name(DmClassRules rules) {
        return rules == DmClassRules::Dos ? "DOS" : "BALANCED";
    }

    /// "dos" or "balanced" (any case); nullopt for anything else.
    static std::optional<DmClassRules> parse_rules(std::string_view word);

    static constexpr int max_name_length = 16;
    static constexpr int max_chat_length = 120;
    static constexpr int max_server_name_length = 48;

    // Pose flags: moving and firing are the owner's word, the rest the
    // server's.
    static constexpr int flag_moving = 1;
    static constexpr int flag_firing = 2;
    static constexpr int flag_dead = 4;
    /// Bits 3-4: the vehicle the player drives (vehicles::VehicleMode), the
    /// server's word (net_game.gd F_VEH_SHIFT).
    static constexpr int vehicle_shift = 3;
    static constexpr int vehicle_mask = 3 << vehicle_shift;
    /// The motion detector is in hand (DOS's network flag 0x10 for record 13,
    /// FUN_00118d4c): the owner's word, kept by the server for a HUMAN on
    /// foot. The others plot the holder on their scanners and hear its sweep.
    static constexpr int flag_scanner = 1 << 5;

    /// Record `record` in hand as pose flags, bits 8-15: the record + 1, 0
    /// none outside 0..254 (DOS's player byte +0x20, which picks the
    /// avatar's gun): the owner's word.
    static constexpr int weapon_bits(int record) {
        return record >= 0 && record < weapon_none
                   ? (record + 1) << weapon_shift
                   : 0;
    }

    /// The record in hand the flags carry, -1 none.
    static constexpr int weapon_of(int flags) {
        return ((flags & weapon_mask) >> weapon_shift) - 1;
    }

    static missions::VehicleMode vehicle_of(int flags) {
        return static_cast<missions::VehicleMode>(
            (flags & vehicle_mask) >> vehicle_shift);
    }

    /// The use key boards the first free vehicle within this distance
    /// (SKYNET.EXE v1.01 0x130c80: 0x78).
    static constexpr float vehicle_board_reach = 120.0f;
    /// How far the server's last pose of a player may be from a vehicle it
    /// boards, or from where it says it climbed out: DOS's reach plus pose lag
    /// (net_game.gd VEHICLE_REACH).
    static constexpr float vehicle_reach = 1400.0f;

    static constexpr double hello_timeout = 10.0;

    /// The password challenge's nonce (bytes).
    static constexpr int nonce_length = 16;

    /// What a server keeps of its password and a client proves it with: SHA-256 of
    /// the UTF-8 text behind a fixed label (the dedicated server's
    /// `password_sha256` is this in hex). The password itself never travels: the
    /// client answers a fresh nonce with password_proof.
    static std::array<std::uint8_t, 32> password_key(std::string_view password);

    /// HMAC-SHA256 of the server's nonce under the password key.
    static std::array<std::uint8_t, 32> password_proof(formats::ByteSpan key,
                                                       formats::ByteSpan nonce);

    /// The proof matches (in constant time).
    static bool proof_matches(formats::ByteSpan key, formats::ByteSpan nonce,
                              formats::ByteSpan proof);

    /// The hitscan ray (60 000) plus pose lag.
    static constexpr float max_hit_range = 64000.0f;

    /// The weapon a level blast (a broken barrel's, a car's) is credited with.
    static constexpr int level_blast_weapon = -2;

    /// A rocket in the air when its shooter died still counts for this long.
    static constexpr double dead_shot_grace = 1.5;

    /// The DOS grab box plus pose lag at full speed.
    static constexpr float pickup_reach = 800.0f;

    /// The per-sender budgets [per second, burst] (net_game.gd RATE_LIMITS).
    enum class Limit {
        Pose,
        Fire,
        Hit,
        SelfHit,
        Chat,
        Pickup,
        Vehicle,
        Class,
        Damage,
        Trigger,
    };

    struct RateLimit {
        double rate = 0.0;
        double burst = 0.0;
    };

    /// The budgets, by Limit.
    static const std::array<RateLimit, 10>& limits();

    /// The game id a master server and a LAN browser know the game by: SkyNET's
    /// and Future Shock's arenas are different games there.
    static std::string game_id(formats::GameKind game) {
        return game == formats::GameKind::FutureShock ? "shock" : "skynet";
    }

    /// The arena is 65 536 units square; a coordinate four times that is
    /// garbage.
    static constexpr float world_bound = 262144.0f;

    /// A reported hit is capped here (the Godot port capped at its biggest
    /// blast on a 100-point scale; the bar itself is 150 points).
    static constexpr float max_hit_damage = 2000.0f;

    /// One kind of a NETLEVEL category: its 16.16 weight and the sprite it
    /// places.
    struct ItemKind {
        int weight = 0;
        int sprite = 0;
    };

    /// A NETLEVEL item category and its kinds.
    struct ItemCategory {
        std::string_view category;
        std::vector<ItemKind> kinds;
    };

    /// DOS's deathmatch item table (SKYNET.EXE v1.01 0x4bc30, filled from
    /// NETLEVEL / the host menu by 0x128488): per NETLEVEL category, in the
    /// order DOS lays them out, its item sprites (keys of PickupTable) with
    /// 16.16 weights that sum to 1. DmItemLayout lays them out as 0x11c407
    /// does. The vehicles (jeeps, hks: 0x4bc80 / 0x4bc88) are not items.
    static const std::vector<ItemCategory>& dos_items();

    /// Player text made safe to show (net_game.gd _clean_text): C0/C1 controls, DEL and the bidi marks,
    /// embeddings, overrides and isolates removed, ends trimmed, length capped.
    static std::string clean_text(std::string_view text, int max_length);

    /// Whether a code point may not be shown.
    static bool is_bad_char(char32_t c);

    /// A reported position is finite and within world_bound on every axis.
    static bool sane_pos(const Vec3& p);

    // ---- encodings shared by both ends ----

    /// The hello: the version first (a mismatch is refused on it alone), the
    /// class, the name, the avatar's index (0..12).
    static void write_hello(retroeng::net::NetWriter& w, DmClass cls,
                            std::string_view name, int avatar = 0);

    /// The game's parameters (after a message id), and the same read back.
    static void write_settings(retroeng::net::NetWriter& w,
                               const DmSettings& settings);
    static DmSettings read_settings(retroeng::net::NetReader& r);

    /// The welcome (DmMsg::welcome): the joiner's id, the game, the roster, the
    /// items, the clock, the vehicles. A network demo's keyframe starts with
    /// one.
    static void write_welcome(retroeng::net::NetWriter& w, int id,
                              const DmSettings& settings,
                              const std::map<int, DmPlayer>& roster,
                              const std::map<int, DmPickup>& items,
                              double time_left, bool running,
                              const std::map<int, DmVehicle>& parked);

    static void write_player(retroeng::net::NetWriter& w, const DmPlayer& p);
    static DmPlayer read_player(retroeng::net::NetReader& r);

    static void write_vehicle(retroeng::net::NetWriter& w,
                              const DmVehicle& v);
    static DmVehicle read_vehicle(retroeng::net::NetReader& r);

    static void write_pickup(retroeng::net::NetWriter& w, const DmPickup& p);
    static DmPickup read_pickup(retroeng::net::NetReader& r);

    /// Every player's frags, deaths and points (with a death and at the round's
    /// end).
    static void write_scores(retroeng::net::NetWriter& w,
                             const std::map<int, DmPlayer>& players);
    static void read_scores(retroeng::net::NetReader& r,
                            std::map<int, DmPlayer>& players);

    /// What a public server tells the master server and answers a ping with.
    static retroeng::net::master::ServerInfo master_info(
        std::string_view game_id, const DmSettings& settings, int humans,
        int bots, bool password);

    /// A LAN reply read back.
    struct DiscoveryInfo {
        std::string name;
        std::string map;
        int players = 0;
        int bots = 0;
        int max = 0;
        int port = 0;
        bool password = false;
    };

    /// The LAN browser's reply: server name, map, humans, bots, cap, game port,
    /// and a flags byte (bit 0: a password; older builds' replies end before
    /// it).
    static std::vector<std::uint8_t> discovery_info(const DmSettings& settings,
                                                    int humans, int bots,
                                                    int port,
                                                    bool password = false);

    /// A discovery reply read back; nullopt when it is not one.
    static std::optional<DiscoveryInfo> read_discovery_info(
        retroeng::net::ByteSpan info);

private:
    // The weapon in hand's pose bits (weapon_bits).
    static constexpr int weapon_shift = 8;
    static constexpr int weapon_mask = 0xFF << weapon_shift;
    static constexpr int weapon_none = 0xFF;
};

}  // namespace skynet::net
