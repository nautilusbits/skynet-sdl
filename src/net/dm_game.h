#pragma once

// Port of SkyNet.Game/Net/DmGame.cs (steps 2 and 3 of docs/multiplayer.md, the
// Godot port's dm_game.gd): the campaign's GameSession plays the arena in
// deathmatch mode with its player controller and weapons; this joins it to the
// wire. The own pose goes out at 20 Hz; the shots the weapons fire go out to be
// drawn by the others; what the weapons strike on another player's body
// (DmAvatar, a sphere target) is reported as a hit; the soldier's own hurts
// (his blast, a fall, the water) go to the server as self-hits
// (Soldier::remote). The server's word sets the bar, kills and respawns. The
// others are caught into a DmFrame, their shots by
// WeaponSystem::remote_fire(). The host is the server and plays as player 1;
// its spawns get the campaign's clear-spawn nudge on its own level.
//
// Step 4: the arena's items are the server's list, asked for when the soldier
// stands in DOS's grab box and taken on the server's word. Step 5: what DmHud
// shows, the chat line, the host's new round, the class for the next life, the
// death view. Step 9: the arena's jeeps and HKs, boarded and left on the
// server's word, this machine's ride the campaign's VehicleRig with its hull
// the server's.
//
// The session outlives the game. The endpoint, the server and the host/client
// belong to the game (the C# host owned them through NetEndpoint).
//
//   the session ─► DmGame ─► DmLink ─► the wire       DmGame keeps the order
//                    ▲──────────┘ DmEvents            of a frame and the round;
//                    │                                its parts their own state.
//   DmBodies DmEngines DmRide DmItems DmDetector      the arena
//   DmScreen DmChat DmNetLines DmNavView              what is shown
//   DmRecording DmDemoView DmCommands                 demos, the console

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "net/dm_avatar.h"
#include "net/dm_bodies.h"
#include "net/dm_chat.h"
#include "net/dm_commands.h"
#include "net/dm_demo_view.h"
#include "net/dm_detector.h"
#include "net/dm_engines.h"
#include "net/dm_events.h"
#include "net/dm_frame.h"
#include "net/dm_items.h"
#include "net/dm_level.h"
#include "net/dm_link.h"
#include "net/dm_nav_view.h"
#include "net/dm_net_lines.h"
#include "net/dm_protocol.h"
#include "net/dm_recording.h"
#include "net/dm_ride.h"
#include "net/dm_run_options.h"
#include "net/dm_screen.h"
#include "net/dm_state.h"
#include "net/motion_detector.h"
#include "retroeng/core/math.h"
#include "world/dropped_sprite.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace retroeng::net {
class NetTransport;
}

namespace skynet::formats {
class GameData;
struct NetLevel;
}  // namespace skynet::formats

namespace skynet::campaign {
class GameSession;
}

namespace skynet::enemies {
class EnemyModels;
}

namespace skynet::net {

using retroeng::Vec3;

class DmArena;
class DmBots;
class NetDemoPlayer;
class NetDemoRecorder;
class ParkedVehicleColliders;

class DmGame : private DmEvents {
public:
    /// The firing flag stays in the pose this long after a shot.
    static constexpr float firing_hold = 0.25f;

    // ---- start ----

    /// Hosts `o`'s arena: the server on its port, the session on the map, the
    /// spawns cleared on the host's level. Null (and why in `error`) when the
    /// map is missing or the port is taken. `transport`: the server's
    /// transport (tests: a loopback one); null listens on UDP as `o` says.
    static std::unique_ptr<DmGame> start_host(
        campaign::GameSession& session, const DmRunOptions& o,
        std::string* error,
        std::unique_ptr<retroeng::net::NetTransport> transport = nullptr);

    /// Joins the game at `o`'s address; the arena loads when the welcome comes.
    /// Null (and why) when the address does not resolve.
    static std::unique_ptr<DmGame> start_client(
        campaign::GameSession& session, const DmRunOptions& o,
        std::string* error,
        std::unique_ptr<retroeng::net::NetTransport> transport = nullptr);

    /// Plays the network demo `player` feeds: a client on its recorded
    /// messages (nothing sent, nothing simulated but the view), the arena
    /// loading on its first keyframe. The player outlives the game.
    static std::unique_ptr<DmGame> start_replay(
        campaign::GameSession& session, net::NetDemoPlayer& player);

    ~DmGame() override;
    DmGame(const DmGame&) = delete;
    DmGame& operator=(const DmGame&) = delete;

    /// The session, the bodies, the wire: what the game put into the session
    /// goes, the connections close. Called by the destructor when not already
    /// done.
    void dispose();

    // ---- live state ----

    bool is_host() const { return link_->is_host(); }
    /// Null on a client.
    DmHost* host() const { return link_->host(); }
    int local_id() const { return link_->local_id(); }

    /// The arena is loaded (the host's at once, a client's on the welcome).
    bool level_up() const { return level_up_; }

    /// The server's spawn put the own player in the arena (poses flow from
    /// then on).
    bool spawned() const { return spawned_; }

    const std::map<int, DmAvatar>& avatars() const { return bodies_.all(); }
    const std::map<int, DmPlayer>& players() const { return link_->players(); }
    /// The arena's items as the server lists them (taken ones too).
    const std::map<int, DmPickup>& pickups() const { return link_->pickups(); }
    /// The arena's vehicles as the server has them (a client's copy).
    std::vector<DmVehicle> vehicles() const { return link_->vehicle_list(); }
    /// The vehicle this machine's player drives (its key), 0 on foot.
    int driving() const { return ride_.driving(); }
    /// The items lying in the arena now, as sprites on their foot.
    const std::vector<DroppedSprite>& items() { return items_.lying(); }

    const DmSettings& settings() const { return link_->settings(); }
    /// Seconds left of a timed round (0 without a time limit).
    double time_left() const { return link_->time_left(); }
    /// Why the round ended (the end-of-round screen is up); null while it
    /// runs.
    const std::optional<std::string>& round_over() const { return round_over_; }
    /// The class the server has this machine's player in (worn since the last
    /// spawn).
    DmClass local_class() const { return link_->local_class(); }

    /// The HUMAN's motion detector reads: record 13 in hand, on foot, alive,
    /// and the soldier in the arena.
    bool detector_active() const;
    /// The motion detector's plot of the others around this machine's player.
    ScannerPlot scanner() const { return detector_.plot(); }
    /// The TERMINATOR's machine vision is on: a machine avatar in the arena,
    /// alive and the head not under water.
    bool machine_vision() const;

    /// Seconds this game has run (the HUD's scrolling and flashing keep to
    /// it).
    double clock() const { return clock_; }

    /// The local bar's top: DOS's 150 points for every class.
    float max_health() const { return DmProtocol::dos_health; }

    /// The scoreboard stays up (the console's `scores`; else it shows while TAB
    /// is held).
    bool show_scores = false;

    /// The keys do nothing to the soldier: not spawned yet, typing, or the
    /// round over.
    bool input_blocked() const;

    DmChat& chat() { return chat_; }
    /// The status lines of the network events.
    DmNetLines& lines() { return lines_; }
    DmNavView& nav_view() { return nav_view_; }

    /// The centre line ("KILLED BY …", "NEW ROUND", "NEXT LIFE: …"); null when
    /// none.
    std::optional<std::string> centre() const;

    /// The red wash of a hit (0..1), fading at 2 a second.
    float hit_flash() const { return screen_.hit_flash(); }

    /// The death view's progress (0 alive, up to 1 lying on the floor).
    float death_view() const;
    DmScreen::DeathPose death_pose(float eye, float pitch) const;

    /// The scoreboard's rows in DOS's order for the round's goal.
    std::vector<const DmPlayer*> scoreboard() const;

    /// The game is over for this machine (the server went, or the connection
    /// failed).
    std::function<void(const std::string&)> ended;

    // ---- every frame ----

    /// One frame (also under a menu: the wire and the server's clock go on):
    /// the network, the others' bodies, the own pose.
    void frame(float seconds);

    /// The others' bodies as they are now, for a draw on another thread.
    void capture(DmFrame& frame);

    /// Each player's look, once.
    std::vector<DmAvatarLook> looks() const;

    /// The models the avatars are drawn with: a drawer made with them goes
    /// before this game does.
    enemies::EnemyModels& models() const { return *models_; }

    // ---- network demos ----

    /// The demo playing (null in a live game).
    NetDemoPlayer* replay() const;
    /// Its camera; null in a live game.
    DmDemoView* demo_view() const { return demo_view_.get(); }
    /// The view is this machine's own player's (always in a live game).
    bool own_view() const;

    /// Starts recording a network demo to `path`; "" (or why not).
    std::string start_recording(std::string path,
                                const formats::GameData* data);

    /// Ends the recording (the caller writes it); null when none ran.
    std::unique_ptr<NetDemoRecorder> stop_recording();

    // ---- the player's keys ----

    /// The use key in a deathmatch, before the level's: in a vehicle it climbs
    /// out; on foot it asks for the first free whole vehicle within
    /// DmProtocol::vehicle_board_reach. True when it took the press.
    bool use_vehicle();

    /// ENTER on the open line: sent (an empty one only closes it).
    void submit_chat();
    void send_chat(std::string_view text) { link_->send_chat(text); }

    /// The host's NEW ROUND. False on a client.
    bool restart() { return link_->restart(); }
    /// A class for the next life.
    void set_class(DmClass cls);

    /// The console's commands of this game (DmCommands).
    void register_commands(retroeng::commands::CommandRegistry& commands);

    /// The arena's level as a client sees it, the server's mirror; null on the
    /// host.
    DmLevelClient* level_client() const { return level_.get(); }

private:
    DmGame(campaign::GameSession& session, std::unique_ptr<DmLink> link,
           NetDemoPlayer* replay);

    // ---- DmEvents: the wire's word ----

    void on_welcome() override;
    void on_disconnected(const std::string& reason) override;
    void on_message(const std::uint8_t* data, std::size_t size) override;
    void on_joined(int id) override;
    void on_left(int id) override;
    void on_pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                 float car_yaw) override;
    void on_fired(int id, int weapon, const Vec3& from,
                  const Vec3& dir) override;
    void on_local_health(float health, float armour, int attacker) override;
    void on_died(int victim, int killer, int weapon) override;
    void on_respawned(int id, const DmSpawn& spawn) override;
    void on_class_changed(int id, DmClass cls) override;
    void on_chat(int from, const std::string& text) override;
    void on_pickup_taken(int key, int by) override;
    void on_items_changed() override;
    /// A seat is a status line, the own one boarded or left; a wreck explodes
    /// where it stands.
    void on_vehicle(const DmVehicle& vehicle, DmVehicleEvent why) override;
    void on_level_state(const LevelUpdate& update) override;
    void on_match_over(const std::string& reason) override;
    void on_restarted() override;

    /// What the game puts into the session (dispose() takes it out).
    void hook_session();
    void unhook_session();

    /// The host's arena: its level the server's, spawns and vehicles placed.
    void host_level(const formats::NetLevel& level, const DmArena& arena);
    /// The host's doors: the LAN and the master server's list.
    void open_doors(const DmRunOptions& o);
    /// Bots on the host's server, pathing on the arena's mesh for the soldier
    /// (DmNav).
    void start_bots();
    /// A client's arena: the level shows the server's state and sends the use
    /// key and the shots on records (step 8).
    bool join_level(int map);
    /// What belonged to the arena goes: the seat, the bodies, the engines, the
    /// round.
    void clear_arena();

    void local_died(int killer, DmNetLines::Death how);
    void local_respawned(const DmSpawn& spawn);
    void wreck(const DmVehicle& vehicle);
    void on_shot(int record, const Vec3& from, const Vec3& dir);
    void on_avatar_hit(DmAvatar& avatar, float points);
    void self_hit(float points);

    void show_centre(std::string text, double seconds);
    /// Playback: the recording player's own records, then (with the others
    /// moved) its body and the camera.
    void replay_local();
    void replay_camera(float seconds);
    /// The own pose goes out (and into the recording).
    void send_pose(float seconds);
    int pose_flags() const;
    /// A keyframe when one is due (the first as soon as the arena is up).
    void record_keyframe();

    campaign::GameSession& session_;
    // The wire goes after everything that hangs on it.
    std::unique_ptr<DmLink> link_;
    std::unique_ptr<DmBots> bots_;
    std::unique_ptr<DmLevelServer> level_server_;
    std::unique_ptr<DmLevelClient> level_;
    /// The server's level states that came before the arena.
    std::vector<LevelUpdate> level_early_;
    std::unique_ptr<enemies::EnemyModels> models_;
    /// The parked vehicles stop bodies and shots as DOS's vehicle records do.
    std::unique_ptr<ParkedVehicleColliders> parked_;

    DmNetLines lines_;
    DmBodies bodies_;
    DmEngines engines_;
    DmRide ride_;
    DmItems items_;
    DmDetector detector_;
    DmChat chat_;
    DmScreen screen_;
    DmNavView nav_view_;
    DmRecording recording_;
    /// Null in a live game.
    std::unique_ptr<DmDemoView> demo_view_;
    DmCommands commands_;

    double clock_ = 0.0;
    bool level_up_ = false;
    bool spawned_ = false;
    bool disposed_ = false;
    float firing_ = 0.0f;
    std::optional<std::string> round_over_;
    double restarted_at_ = -std::numeric_limits<double>::infinity();
};

}  // namespace skynet::net
