#pragma once

// Port of SkyNet.Game/Campaign/GameSession.cs: one player's campaign, headless:
// the mission, the map being played, the soldier and his weapons. The app draws
// it; tests and scripts drive it with the same calls. The parts own their state;
// the session keeps the order they run in:
//
//   MissionLibrary, MissionRoute   the files, the instance being played
//   MissionKit, MissionEnd         what it began with, how it ends
//   MapStates                      every visited map of the mission
//   MapWorld, MapRobots,           the map being played
//   LevelTargets, LevelPickups
//   SoldierHazards, RobotScanner   the soldier on it
//   SessionSounds, SessionTexts, MessageTyping, SessionReport
//   BehaviourBridge                the level behaviour's effects on all of them
//
// A mission is played from its mission file (MissionFile): the map instances and
// the links between them. An 0xF0 exit follows its link (back = the previous
// instance; an exit the file does not list goes to its record's target map) and
// places the player at marker set N facing marker N + 1.
//
// Mission end (MissionEnd): WELL DONE starts the next mission; FAILED restarts
// the mission from its first map with the kit it began with (DOS RESTART
// MISSION); with auto_restart off it holds there and offers the restart to the
// app (SessionListener::restart_offered).
//
// Deviations from the C# session, all of them ownership or presentation only:
// MapState owns its parsed MapFile; the block and mission providers return a
// shared_ptr; the cosmetic generators are values (the impact pieces and a map's
// robots take a copy), so only the cosmetic draw order can differ from C#'s
// shared generator, never the simulation.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"
#include "retroeng/core/world_definition.h"
#include "retroeng/physics/collision_world.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "data/location_names.h"
#include "formats/briefing.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "gameplay/automap/automap_seen.h"
#include "gameplay/campaign/behaviour_bridge.h"
#include "gameplay/campaign/deathmatch_hooks.h"
#include "gameplay/campaign/full_pickups.h"
#include "gameplay/campaign/hit_flash.h"
#include "gameplay/campaign/level_pickups.h"
#include "gameplay/campaign/level_targets.h"
#include "gameplay/campaign/map_robots.h"
#include "gameplay/campaign/map_states.h"
#include "gameplay/campaign/map_world.h"
#include "gameplay/campaign/message_typing.h"
#include "gameplay/campaign/mission_end.h"
#include "gameplay/campaign/mission_kit.h"
#include "gameplay/campaign/mission_library.h"
#include "gameplay/campaign/mission_route.h"
#include "gameplay/campaign/mission_stats.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/campaign/robot_scanner.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/campaign/session_listener.h"
#include "gameplay/campaign/session_report.h"
#include "gameplay/campaign/session_sounds.h"
#include "gameplay/campaign/session_texts.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/campaign/soldier_hazards.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"
#include "world/behaviour/level_behaviour.h"
#include "world/behaviour/mission_progress.h"
#include "world/dropped_sprite.h"
#include "world/missions/torpedo_ride.h"
#include "world/missions/vehicle_mode.h"
#include "world/night_moon.h"
#include "world/water/water_breath.h"
#include "world/water/water_level.h"

namespace skynet::baking {
class MapBlock;
}

namespace skynet::campaign {

class GameSession {
public:
    static constexpr int ticks_per_second = 60;
    static constexpr float dt = 1.0f / ticks_per_second;
    /// The seed a new session's random() starts from.
    static constexpr std::uint64_t default_seed = 1;
    /// The cosmetic generator's seed (C# 0xC05E71C).
    static constexpr std::uint64_t cosmetic_seed = 0xC05E71C;

    /// `data` must outlive the session; `sounds` may be null (a headless run).
    explicit GameSession(formats::GameData& data,
                         audio::SoundBank* sounds = nullptr);
    ~GameSession();

    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    formats::GameData& data() const noexcept { return *data_; }
    audio::SoundBank* sounds() const noexcept { return sounds_.bank(); }

    /// The missions this game plays (the table's; mods are not mounted here).
    const missions::MissionTable& table() const noexcept { return table_; }
    /// The world the player and the weapons collide with; its content follows
    /// the map.
    retroeng::physics::CollisionWorld& world() noexcept {
        return world_.world();
    }
    /// The level alone (no doors, movers or robots): what the walkers' and
    /// the bots' nav meshes bake from; null before a map is in.
    const retroeng::physics::CollisionWorld* static_world() const noexcept {
        return world_.level();
    }
    /// world() plus the live robots: what the soldier and his vehicle move in.
    retroeng::physics::CollisionWorld& player_world() noexcept {
        return world_.player_world();
    }
    /// The automap's seen set on the current map (DOS FUN_00136fb1 marks it;
    /// a map change and the clear cheat empty it; a save keeps it).
    automap::AutomapSeen& seen() noexcept { return automap_seen_; }

    player::PlayerController& player() noexcept { return player_; }
    const player::PlayerController& player() const noexcept { return player_; }
    Soldier& soldier() noexcept { return soldier_; }
    const Soldier& soldier() const noexcept { return soldier_; }
    weapons::WeaponSystem& weapons() noexcept { return weapons_; }
    const weapons::WeaponSystem& weapons() const noexcept { return weapons_; }
    /// The radiation dose a second at the soldier this tick (RADCOUNT;
    /// Radiation).
    int radiation_dose() const noexcept { return hazards_.radiation_dose(); }
    /// The red flash of a hit the soldier lived through.
    HitFlash& hit_flash() noexcept { return hit_flash_; }

    /// The night moon's joke (hits, the fall).
    NightMoon& moon() noexcept { return moon_; }

    SessionListener* listener() const noexcept {
        return report_.listener();
    }
    void set_listener(SessionListener* listener) noexcept {
        report_.set_listener(listener);
    }

    /// The STATISTICS counters: this mission's row and the career.
    MissionStats& stats() noexcept { return stats_; }
    /// The STATISTICS page for the briefing mission_started() opens: the
    /// mission just finished and the career with it, frozen before the new
    /// mission's row begins; no row (STATS ARE NOT YET AVAILABLE) on a new game
    /// or a restart, as in DOS.
    const StatSheet& briefing_stats() const noexcept { return briefing_stats_; }
    /// The player's name and call sign from the new-game dialog (per game,
    /// saved with it).
    Pilot& pilot() noexcept { return pilot_; }
    const Pilot& pilot() const noexcept { return pilot_; }
    /// STRINGS.PRS's text for `key` (its first, [english], definition);
    /// `fallback` without the file or the key.
    std::string text(std::string_view key, std::string_view fallback) const {
        return texts_.text(key, fallback);
    }
    const SessionTexts& texts() const noexcept { return texts_; }

    /// The current map's robots (null: no map yet, or a deathmatch).
    enemies::Robots* robots() noexcept { return robots_.get(); }
    /// Mission 5's torpedo ride while it runs (MAP.250 entered from MAP.253):
    /// the keys are locked and the view is the ride's; null otherwise.
    missions::TorpedoRide* torpedo() noexcept { return torpedo_.get(); }
    /// The current map's water surface (null: a dry map).
    water::WaterLevel* water() noexcept {
        MapState* state = maps_.current();
        return state != nullptr && state->water ? &*state->water : nullptr;
    }
    /// The soldier's held breath under water.
    water::WaterBreath& breath() noexcept { return hazards_.breath(); }

    /// The simulation's one generator: the level behaviour of every map, the
    /// robots and their brains and wreckage, the drops, the breath. Its state
    /// is saved with a game. Draw from it only inside a tick and only for what
    /// changes the game.
    retroeng::SimRandom& random() noexcept { return random_; }
    /// Draws for sound and looks alone (which explosion sample, where a blast's
    /// extra flashes stand, the impact sparks, where the bubbles sound): never
    /// random(), so audio and effects can never shift the simulation. Not
    /// saved, not hashed.
    retroeng::SimRandom& cosmetic() noexcept { return cosmetic_; }

    /// DIFFICULTY's four multipliers: the robots' fire rate and the weapons'
    /// damage both ways.
    const enemies::Difficulty& difficulty() const noexcept {
        return robots_.difficulty();
    }
    void set_difficulty(const enemies::Difficulty& difficulty);

    /// ROBOT AI: DOS's movement (Classic, the default here; the settings'
    /// default is Improved) or the Improved one, for the robots of this map
    /// and the next.
    enemies::RobotAi robot_ai() const noexcept { return robots_.ai(); }
    void set_robot_ai(enemies::RobotAi ai);

    /// FULL PICKUPS: DOS's TAKE (the default) or LEAVE (FullPickups).
    FullPickups full_pickups = FullPickups::Take;

    /// The robots' settings: the nav cache folder (NavCache), console
    /// `navmesh`.
    MapRobots& map_robots() noexcept { return robots_; }

    /// A network deathmatch arena (start_deathmatch()): no robots, no mission,
    /// none of the map's own pickups (the server's items come instead), no
    /// DIFFICULTY, and death is the server's business (no MISSION FAILED); the
    /// keys are dead while the soldier is.
    bool deathmatch() const noexcept { return deathmatch_; }

    /// The player's keys and mouse reach the soldier this tick: playing, not
    /// riding a torpedo, alive in a deathmatch.
    bool steering() const;

    /// The motion detector reads (FUN_0011ff00 from the weapon draw
    /// 0x125d1a: record 13 in hand, alive): playing, on foot, out of a
    /// torpedo. A deathmatch has its own (DmGame's).
    bool detector_active() const;

    /// The motion detector's plot of the robots round the soldier
    /// (Robots::listed, Scanner::scan); read while detector_active().
    weapons::ScannerPlot scanner() const {
        return scanner_.plot(robots_.get());
    }

    /// What a network game takes over.
    DeathmatchHooks deathmatch_hooks;

    /// The ambient loops the current map runs (source record -> sound and
    /// place).
    const std::map<int, SessionLoop>& loops() const;

    /// A network game's NEW ROUND: the current map's level back to `start`
    /// (doors, switches, breakables as the arena started), its breakables
    /// targets again, its ambient loops those of `loops` (the ones running at
    /// the start). The robots, the pickups and the soldier are left alone.
    void reset_level(const behaviour::BehaviourSnapshot& start,
                     const std::map<int, SessionLoop>& loops);

    /// After MISSION FAILED, restart by itself (scripts, tests); false: hold at
    /// SessionPhase::Failed and ask the listener
    /// (SessionListener::restart_offered).
    bool auto_restart = true;

    /// Called before the session replaces the map or its robots (an exit, a
    /// load, a restart), maybe more than once per change: the host's one free
    /// point (AppHost::change_world) waits for a frame-build thread still
    /// reading them and moves the map's epoch. Null: nothing waits.
    std::function<void()> before_change;

    /// Lines for the console (map changes, objectives); null: silent.
    SessionReport::Logger logger;

    /// A map's baked block (BlockStore::load) by its block map, when there is
    /// one: its collision triangles are used instead of building them from the
    /// raw files. Null or a null result: the level is built from the raw
    /// files.
    std::function<std::shared_ptr<const baking::MapBlock>(int)> blocks;

    /// A mission's file through the mods (the system mod's); null or a null
    /// result: generated from the data in memory (MissionGenerator). The
    /// session keeps the returned file.
    MissionLibrary::Provider missions;

    const std::optional<missions::Mission>& mission() const noexcept { return mission_; }
    /// The mission file being played (null: a loose map).
    missions::MissionFile* mission_file() noexcept { return route_.file(); }
    /// The map instance being played (null before the first map).
    const retroeng::WorldInstance* instance() const noexcept {
        return route_.instance();
    }
    /// Where the player is among the mission's instances.
    const MissionRoute& route() const noexcept { return route_; }
    /// The mission's briefing (null: none).
    const formats::Briefing* briefing() const noexcept {
        return briefing_ ? briefing_.get() : nullptr;
    }
    behaviour::MissionProgress& progress() noexcept { return progress_; }
    const behaviour::MissionProgress& progress() const noexcept {
        return progress_;
    }
    SessionPhase phase() const noexcept { return end_.phase(); }

    /// The banner DOS draws over the frozen frame at the mission's end
    /// ("welldone.img", or "failed.img" when the failed bit 0x1000 is set),
    /// centred on the view centre; null while playing and after the campaign.
    const char* banner_image() const { return end_.banner_image(); }

    int map_number() const noexcept { return route_.map(); }
    int previous_map() const noexcept { return route_.previous().map; }
    /// The current map as parsed (null before the first map).
    const formats::MapFile* map_file() const noexcept {
        return maps_.map_file();
    }
    const formats::WldTerrain* wld() const noexcept {
        return world_.wld();
    }
    behaviour::LevelBehaviour* behaviour() noexcept {
        return maps_.behaviour();
    }
    /// The current map's pickups taken (the level hides these sprites).
    const std::set<int>& taken_pickups() const;
    /// The current map's pickups still lying there: their record and where they
    /// stand.
    std::vector<std::pair<int, retroeng::Vec3>> pickups_left() const {
        return pickups_.left();
    }
    /// What destroyed records left on the current map (pickups and burning
    /// wrecks), for the renderer: the sprite index and its foot.
    const std::vector<DroppedSprite>& drops() const;
    /// The robots killed on the current map, by marker or spawn-sprite offset.
    const std::set<int>& dead() const;
    /// Maps entered since the session began (a counter for presenters and
    /// tests).
    int maps_entered() const noexcept { return maps_entered_; }
    /// The "YOU ENTERED <location>" line of the map just entered, for the
    /// presenter to queue after the level start empties the status lines; null
    /// when the map has no name.
    const std::string* entered_line() const noexcept {
        return entered_line_ ? &*entered_line_ : nullptr;
    }
    float clock() const noexcept { return clock_; }

    // ---------------------------------------------------------------- missions

    /// Starts mission `mission` on its first map (or on `map`, a side area of
    /// it): the counter from its briefing, every per-map state dropped, the kit
    /// and body taken as the restart snapshot.
    void start_mission(const missions::Mission& mission,
                       std::optional<int> map = std::nullopt,
                       bool restart = false);

    /// Starts the game on MAP.<map>: the mission starting there, else the one
    /// whose decade holds it (entered on that map), else a loose map with no
    /// counter.
    void start_at(int map);

    /// A network deathmatch on MAP.<map>: a loose map with deathmatch() on,
    /// full health, the kit as it is. The soldier stands at the map's start
    /// until the server's spawn moves him. False when the map is not in the
    /// data.
    bool start_deathmatch(int map);

    /// Leaves deathmatch mode (the network game ended): the session's
    /// DIFFICULTY applies again, so whatever starts or loads next is a campaign
    /// game. The map stays as it is.
    void end_deathmatch();

    /// RESTART MISSION: back to the first map with the kit the mission began
    /// with.
    void restart_mission();

    // ---------------------------------------------------------------- maps

    /// Leaves the current map (its state stays with the mission) and enters
    /// MAP.<map> at marker set `marker_set` (-1: its start). False when the map
    /// is not in the data (the exit is refused).
    bool enter_map(int map, int marker_set);

    /// Enters the mission file's instance `id` at marker set `marker_set`;
    /// false when the file has no such instance or its map is not in the data.
    bool enter_instance(const std::string& id, int marker_set);

    /// The play-test's hot reload: the current map entered afresh from its
    /// files as they are now, the soldier left where he stands; the map he came
    /// from stays the one he came from. False when no map is in play or it no
    /// longer loads.
    bool reload_map();

    // ---------------------------------------------------------------- save and
    // load

    /// The vehicle layer: a save keeps its ride, a load puts it back after the
    /// map is entered. Null: no vehicles, every save on foot.
    void set_ride(VehicleSaver* ride) noexcept { ride_ = ride; }
    VehicleSaver* ride() const noexcept { return ride_; }

    /// Runs right after the soldier's move each tick with where he stood before
    /// it (the vehicle rig's map border puts a move that left the fence back).
    std::function<void(const retroeng::Vec3&)> moved;

    /// A save can be taken: a map is being played, no doorway is under way, the
    /// torpedo ride is not running, the mission has not ended and it is not a
    /// deathmatch.
    bool can_save() const;

    /// The game as it stands, for a save (can_save() first): the mission and
    /// its counter, the map and where the soldier stands, his body and kit (and
    /// the kit the mission began with, for RESTART MISSION), every visited map
    /// of the mission and the current map's robots. `when_ticks` is a
    /// DateTime's ticks (SaveGame::saved). Throws std::logic_error when the
    /// game cannot be saved now.
    SaveGame capture(std::int64_t when_ticks);
    /// The same, stamped with now.
    SaveGame capture();

    /// Puts a capture()d game back and resumes play on its map: the mission and
    /// its counter, every visited map's state, the soldier where he stood with
    /// his body and kit, the current map's robots. No briefing is shown. Throws
    /// SaveFormatException when the save is from the other game or names a
    /// mission or map this data does not have; the session is left as it was
    /// then.
    void load(const SaveGame& save);

    // ---------------------------------------------------------------- the tick

    /// One fixed tick: the soldier moves, the guns fire, the level behaves (use
    /// key, floor, crosshair), lifts carry him, pickups are taken; then a
    /// doorway taken changes the map, and the mission's end is timed.
    void tick(const retroeng::TickInput& input,
              const player::PlayerActions& actions,
              const weapons::WeaponInput& weapons_input, bool use);

    /// A dedicated server's tick (no player of its own): the level behaves
    /// (movers travel, chains and cues run, walk-in triggers are the server's
    /// sweep of the other bodies) and the water glides; the session's own
    /// soldier is not stepped.
    void tick_server();

    /// An item's effect: the pool topped up, health, armour, the weapon owned
    /// and selected, the "PICKED UP" line and its sound; always consumed.
    void apply(const PickupItem& item) { pickups_.apply(item); }

    /// The mission counted as done now (the console's `win`, DOS's "win"
    /// cheat): MISSION COMPLETE after the usual delay, as the last objective
    /// would. False when not playing a map.
    bool complete_mission();

    /// Skips the end screen's wait (a key on WELL DONE / FAILED).
    void skip_end_screen();

private:
    /// Where a loaded game puts the soldier instead of a marker set.
    struct Placement {
        retroeng::Vec3 feet;
        float yaw = 0.0f;
        float pitch = 0.0f;
        bool noclip = false;
    };

    /// The weapons', the soldier's and the moon's calls.
    void wire();

    // ---- missions
    void set_mission_file(std::shared_ptr<missions::MissionFile> file);
    /// No mission: loose maps, no counter.
    void leave_mission();
    /// The robots and every visited map forgotten.
    void drop_maps();
    void fail(bool died);
    /// The mission's end and what comes after it.
    void time_the_end();
    void after_complete();
    /// The session's clock from 0 (a mission's start, a load): what is timed on
    /// it starts afresh, so a run from here does not depend on how long the
    /// session ran before.
    void reset_clock();

    // ---- maps
    bool enter(const retroeng::WorldInstance& target, int marker_set,
               std::optional<Placement> place);
    /// The map's ground and the state kept for it; true: a fresh one.
    bool enter_state(formats::MapFile parsed);
    void build_world(const MapState& state);
    void place_player(const MapState& state, int marker_set,
                      const std::optional<Placement>& place);
    /// What the soldier arrives in on this map (foot, jeep, HK).
    missions::VehicleMode arrival_mode() const;
    /// A fresh map's behaviour starts; one visited before is armed again where
    /// it was left.
    void start_behaviour(MapState& state, bool fresh);
    void leave_map();
    void take_exit(const behaviour::ExitRequest& exit);
    LevelPickups::Items items() const {
        return deathmatch_ ? LevelPickups::Items::server
                           : LevelPickups::Items::map;
    }

    // ---- save and load
    void restore_maps(
        const SaveGame& save,
        const std::map<int, std::shared_ptr<formats::MapFile>>& files);
    void restore_place(const SaveGame& save);

    // ---- the tick
    bool riding() const { return torpedo_ && torpedo_->riding(); }
    SoldierHazards::Play play() const {
        return end_.playing() ? SoldierHazards::Play::running
                              : SoldierHazards::Play::stopped;
    }
    /// The level's tick: the use key, lifts, pickups.
    void tick_level(bool playing, bool use);
    void tick_torpedo();
    void scanner_tick();
    /// The record under the crosshair within the use ray (-1 none).
    int aimed();
    /// A hit for the statistics: a shot of the soldier's (or his vehicle's)
    /// whose impact damaged something other than him (DOS FUN_0012311f counts
    /// the impact once, not its blast).
    void count_hit(const weapons::ShotReport& report);

    // ---- the session's parts, in the order they must be built and destroyed
    formats::GameData* data_;
    SessionReport report_;
    SessionSounds sounds_;
    SessionTexts texts_;
    retroeng::SimRandom random_{default_seed};
    retroeng::SimRandom cosmetic_{cosmetic_seed};
    MapWorld world_;
    player::PlayerController player_;
    /// The automap's seen set (cleared on a map change, saved in format 9).
    automap::AutomapSeen automap_seen_;
    Soldier soldier_;
    DamageTargets targets_;
    weapons::WeaponSystem weapons_;
    NightMoon moon_;
    data::LocationNames locations_;
    MissionStats stats_;
    missions::MissionTable table_;
    MissionLibrary library_;
    MissionRoute route_;
    MissionKit kit_;
    MissionEnd end_;
    MessageTyping typing_;
    MapRobots robots_;
    LevelTargets level_targets_;
    LevelPickups pickups_;
    SoldierHazards hazards_;
    RobotScanner scanner_;
    BehaviourBridge bridge_;
    behaviour::MissionProgress progress_{0};
    MapStates maps_;

    StatSheet briefing_stats_;
    // DOS's start-up pair until NEW GAME's dialog or a save names him: a
    // --map / --mission run's whoami and #N read "Noname", not "".
    Pilot pilot_ = Pilot::defaults(texts_.strings());
    bool deathmatch_ = false;
    std::optional<missions::Mission> mission_;
    std::shared_ptr<const formats::Briefing> briefing_;
    float clock_ = 0.0f;
    int maps_entered_ = 0;
    std::optional<std::string> entered_line_;
    HitFlash hit_flash_;
    std::unique_ptr<missions::TorpedoRide> torpedo_;
    /// The vehicle layer (VehicleSaver): never owned, may be null.
    VehicleSaver* ride_ = nullptr;
};

}  // namespace skynet::campaign
