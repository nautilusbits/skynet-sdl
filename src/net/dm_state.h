#pragma once

// Port of SkyNet.Game/Net/DmState.cs: a deathmatch game's parameters, its
// roster, the pickups lying in the arena, its spawns and its vehicles. Plain
// data: the server owns the state, clients keep their copies from its
// messages.

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "formats/net_level_list.h"
#include "net/dm_protocol.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

using retroeng::Vec3;

/// A deathmatch game's parameters (the Godot port's Net.settings): the arena
/// from NETLEVEL.PRS, the host's limits, bots.
struct DmSettings {
    /// The goal limits DOS starts with (FUN_00128449: 10000 points, 10 kills,
    /// 10 lives, 5 minutes; NETLEVEL.PRS has no amount, the host menu sets it,
    /// at least 1).
    static int default_limit(DmGoal goal);

    /// NETLEVEL.PRS's goal word (time, points, kills, lives); kills for anything
    /// else.
    static DmGoal parse_goal(std::string_view word);

    std::string server_name = "SKYNET";
    int map = 605;
    std::string arena;

    /// Humans at most; 0 = DmProtocol::max_peers.
    int max_players = 0;

    /// Minutes; 0 = no time limit (the port's TIME box, on any goal; a TIME
    /// goal's limit is goal_limit minutes).
    int time_limit_minutes = 0;

    /// What ends the round (NETLEVEL.PRS `goal`, or the host menu's GOAL).
    DmGoal goal = DmGoal::Kills;

    /// The goal's limit: points, kills, deaths of one player, or minutes;
    /// 0 = none.
    int goal_limit = 0;

    /// The kill limit when the goal is KILLS (the HUD's FRAGS n/limit), else 0.
    int frag_limit() const {
        return goal == DmGoal::Kills ? goal_limit : 0;
    }

    /// The round's length in seconds: the TIME goal's minutes and the TIME box,
    /// the shorter (0 = untimed).
    double round_seconds() const {
        const int goal_minutes = goal == DmGoal::Time ? goal_limit : 0;
        const int minutes =
            goal_minutes > 0 && time_limit_minutes > 0
                ? std::min(goal_minutes, time_limit_minutes)
                : std::max(goal_minutes, time_limit_minutes);
        return static_cast<double>(minutes) * 60.0;
    }

    /// The console's cheats work in this game (the host's --cheats or the
    /// menu's CHEATS; DOS refuses its flagged CHEAT.PRS codes in a network
    /// game, FUN_00142658).
    bool cheats = false;
    bool replenish = true;
    int bots = 0;
    int bot_skill = 1;
    int scoring_kill = 500;
    int scoring_death = 400;
    int scoring_hit = 100;
    std::string time_setting = "night";

    /// The host's CLASSES (sent in the welcome, so every machine plays the same
    /// rules).
    DmClassRules classes = DmClassRules::Balanced;
    std::map<std::string, int> items;

    /// The settings NETLEVEL.PRS gives `level`.
    static DmSettings from(const formats::NetLevel& level,
                           std::string_view server_name);
};

/// One player of the roster (human or bot). Ids: the host 1, clients 2 and up,
/// bots negative, 0 = the world (drowning, radiation).
struct DmPlayer {
    int id = 0;
    std::string name;

    /// Which of DOS's two classes the player is.
    DmClass cls = DmClass::Human;

    /// Which of DOS's thirteen avatars (DmAvatarTable, 1..13) the body wears,
    /// always one of `cls`.
    int avatar = 1;
    bool bot = false;

    /// Kills (DOS's stat 1, player record +0x41): +1 a kill; a suicide or a
    /// death to the world takes none away (FUN_00122b52: killer 0, only the
    /// death is counted).
    int frags = 0;
    int deaths = 0;

    /// NETLEVEL.PRS scoring: + scoring_kill a kill, + scoring_hit a hit,
    /// − scoring_death a death.
    int points = 0;

    float health = 0.0f;

    /// 0..1 of the bar (DOS armour, see DmServer::apply_damage).
    float armour = 0.0f;
    bool alive = false;
    Vec3 position;
    float yaw = 0.0f;
    float pitch = 0.0f;
    int weapon = 1;
};

/// An item lying in the arena: a sprite index of campaign::PickupTable. A drop
/// (what a broken crate left) does not come back.
struct DmPickup {
    int key = 0;
    int sprite = 0;
    Vec3 position;
    bool taken = false;
    bool drop = false;
};

/// A spawn: feet and yaw (radians about +Y, 0 looking −Z).
struct DmSpawn {
    Vec3 feet;
    float yaw = 0.0f;
};

/// A deathmatch vehicle (NETLEVEL.PRS `jeeps` / `hks`, step 9; SKYNET.EXE
/// v1.01's 0x2E-byte records at 0x51F00): where it is parked (or where its
/// driver last said it was), who drives it (0 nobody; DOS's occupied bit 4),
/// its hull and whether it is a wreck (DOS's bit 8). The server's state;
/// clients keep a copy from its messages.
struct DmVehicle {
    int key = 0;
    missions::VehicleMode kind = missions::VehicleMode::Foot;

    /// Its marker: a new round parks it here again.
    Vec3 home;
    float home_yaw = 0.0f;

    /// The bottom of the hull (the driver's body position while driven).
    Vec3 position;
    /// The heading (the jeep's car yaw; the HK's is the view's).
    float yaw = 0.0f;

    /// The player in the seat; 0 parked.
    int driver = 0;

    /// The hull's points (vehicles::Hull: 1000 jeep, 1500 HK).
    float hull = 0.0f;

    /// Blown up: not drawn, not boarded, for the rest of the round (DOS never
    /// clears bit 8).
    bool wrecked = false;
};

/// Why a vehicle's state went out (DmMsg::vehicle_state).
enum class DmVehicleEvent : std::uint8_t {
    /// A seat taken or left, a hull worn, a place: just the new state.
    Changed = 0,
    /// The hull reached zero now: the explosion where it stands (DOS event
    /// 0xF).
    Wrecked = 1,
    /// Back at its marker, whole: a new round.
    Returned = 2,
};

}  // namespace skynet::net
