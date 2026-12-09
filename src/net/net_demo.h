#pragma once

// Port of SkyNet.Game/Demos/NetDemo.cs: SkyNET's network demos on the engine's
// NetDemoData (the header fields, the keyframe snapshot, the refusal of another
// game or protocol), the recorder (the messages tapped from the wire, the
// player's own records, a keyframe every ten seconds) and the player (the
// entries fed back against a clock, the own poses interpolated).

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/net_demo.h"
#include "retroeng/net/net_writer.h"
#include "retroeng/net/replay_transport.h"
#include "net/dm_state.h"

namespace retroeng::net {
class NetReader;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::net {
struct LevelUpdate;
}

namespace skynet::net {

/// Who made a network demo: a client, a host (what a client playing as the
/// host's player would receive), or a dedicated server (what a client playing
/// as nobody would receive).
enum class NetDemoRole { Client, Host, Dedicated };

/// The recording player's own records in a network demo (NetDemoKind::Local):
/// the first byte says which.
class NetDemoLocal {
public:
    /// Feet, view yaw, pitch, eye height, pose flags, car yaw, the weapon in
    /// hand.
    static constexpr std::uint8_t pose = 1;
    /// A shot: weapon record, from, along.
    static constexpr std::uint8_t fire = 2;
    /// A hit the player reported: victim, points, weapon.
    static constexpr std::uint8_t hit = 3;
    /// A keyframe's local state: spawned, health, armour, dead (the death
    /// view), the round's end.
    static constexpr std::uint8_t state = 4;

    static std::vector<std::uint8_t> write_pose(
        retroeng::net::NetWriter& w, const retroeng::Vec3& feet, float yaw,
        float pitch, float eye, int flags, float car_yaw, int weapon);
    static std::vector<std::uint8_t> write_fire(retroeng::net::NetWriter& w,
                                                int weapon,
                                                const retroeng::Vec3& from,
                                                const retroeng::Vec3& dir);
    static std::vector<std::uint8_t> write_hit(retroeng::net::NetWriter& w,
                                               int victim, float points,
                                               int weapon);
    static std::vector<std::uint8_t> write_state(
        retroeng::net::NetWriter& w, bool spawned, float health, float armour,
        bool dead, std::string_view round_over);
};

/// One own pose of the recording player, read back.
struct NetDemoPose {
    std::int64_t time = 0;
    retroeng::Vec3 feet;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float eye = 0.0f;
    int flags = 0;
    float car_yaw = 0.0f;
    int weapon = 0;

    static NetDemoPose read(std::int64_t time,
                            const std::vector<std::uint8_t>& data);
};

/// Where another player stands, as a keyframe tells it.
struct NetDemoPlayerPose {
    retroeng::Vec3 feet;
    float yaw = 0.0f;
    float pitch = 0.0f;
    int flags = 0;
    float car_yaw = 0.0f;
};

/// SkyNET's network demos: the header fields, the keyframe snapshot and the
/// refusal of another game or protocol.
class NetDemo {
public:
    /// A keyframe every this many seconds.
    static constexpr double keyframe_seconds = 10.0;

    /// Own poses go into the demo at most this often (a second).
    static constexpr double pose_hz = 60.0;

    static constexpr const char* key_game = "game";
    static constexpr const char* key_build = "build";
    static constexpr const char* key_data = "data";
    static constexpr const char* key_protocol = "protocol";
    static constexpr const char* key_role = "role";
    static constexpr const char* key_local_id = "local id";
    static constexpr const char* key_local_name = "local name";
    static constexpr const char* key_server = "server";
    static constexpr const char* key_map = "map";
    static constexpr const char* key_arena = "arena";
    static constexpr const char* key_goal = "goal";
    static constexpr const char* key_goal_limit = "goal limit";
    static constexpr const char* key_time = "time limit";
    static constexpr const char* key_classes = "classes";
    static constexpr const char* key_cheats = "cheats";
    static constexpr const char* key_bots = "bots";
    static constexpr const char* key_bot_skill = "bot skill";
    static constexpr const char* key_replenish = "replenish";
    static constexpr const char* key_keyframes = "keyframe seconds";
    static constexpr const char* key_recorded = "recorded";
    /// The seed the host's bots derive their streams from (DmBots::seed): the
    /// match can be played again.
    static constexpr const char* key_bot_seed = "bot seed";

    /// A new demo's header: the game, the build, the protocol, who records it
    /// and the host's rules.
    static retroeng::NetDemoData create(const formats::GameData* data,
                                        NetDemoRole role, int local_id,
                                        std::string_view local_name,
                                        const net::DmSettings& settings);

    /// The host's rules in the header (the welcome carries them too; these are
    /// for listing).
    static void set_rules(retroeng::NetDemoData& d,
                          const net::DmSettings& settings);

    /// Why this build cannot play `d` (another game, another network
    /// protocol, no keyframe to start from); nullopt when it can. Another
    /// build or other data only warn.
    static std::optional<std::string> refusal(
        const retroeng::NetDemoData& d, const formats::GameData* data,
        std::vector<std::string>& warnings);

    static int local_id(const retroeng::NetDemoData& d);

    /// A keyframe: what a client joining now would be told (the welcome as
    /// `local_id`, where everybody alive stands, the map's state laid over its
    /// start, the vehicle the player drives, the round's end), then the
    /// player's own state and pose.
    static std::vector<std::uint8_t> keyframe(
        int local_id, const net::DmSettings& settings,
        const std::map<int, net::DmPlayer>& players,
        const std::map<int, net::DmPickup>& pickups, double time_left,
        bool running, const std::map<int, net::DmVehicle>& vehicles,
        const std::function<NetDemoPlayerPose(const net::DmPlayer&)>& pose_of,
        const net::LevelUpdate* overlay,
        const std::optional<std::string>& round_over,
        const std::vector<std::uint8_t>* local_state,
        const std::vector<std::uint8_t>* local_pose);
};

/// Records a network demo: the messages tapped from the wire, the player's own
/// records, a keyframe when one is due. Nothing goes in before the first
/// keyframe (a join's welcome comes as one). The clock is the owner's (`clock`,
/// seconds).
class NetDemoRecorder {
public:
    NetDemoRecorder(retroeng::NetDemoData& demo, std::string path);

    retroeng::NetDemoData& demo;
    std::string path;

    /// The owner's clock now (seconds; any origin).
    double clock = 0.0;

    /// The first keyframe is in: messages are kept from now on.
    bool started() const;

    /// A keyframe is due: the first, then one a frame or so before every
    /// `keyframe_seconds` mark, so a seek to a whole mark finds the one just
    /// before it.
    bool keyframe_due() const;

    /// An own pose is due (at most `pose_hz` a second).
    bool pose_due() const;

    /// Seconds recorded so far.
    double seconds() const;

    void keyframe(const std::vector<std::uint8_t>& packed);

    /// A message from the server (the id byte first). The password challenge
    /// is never kept.
    void message(const std::uint8_t* data, std::size_t size);

    void local(const std::vector<std::uint8_t>& data);

    /// Writes the file; the path written.
    std::string save();

private:
    std::int64_t now() const;

    double start_ = 0.0;
    bool has_start_ = false;
    int keys_ = 0;
    double last_pose_ = -1e300;
};

/// Plays a network demo's entries against a clock: the messages go into a
/// ReplayTransport for the client code to poll, the own records to the game, a
/// keyframe only where playback starts or seeks to. Speed and pause are the
/// owner's (it decides how far advance() goes).
class NetDemoPlayer {
public:
    explicit NetDemoPlayer(std::shared_ptr<const retroeng::NetDemoData> demo);

    std::shared_ptr<const retroeng::NetDemoData> demo;
    retroeng::net::ReplayTransport transport;
    int local_id = 0;

    /// The playback's time (seconds from the demo's start).
    double time = 0.0;
    bool seeked = false;

    /// The own records due (in order) since the last advance(), for the game
    /// to apply after the messages of the same step are polled.
    std::vector<std::vector<std::uint8_t>> due_local;

    double length() const;
    bool done() const;

    /// Times of the keyframes (seconds).
    std::vector<double> keyframe_times() const;

    /// Moves the clock on by `seconds` and queues what came due.
    void advance(double seconds);

    /// Goes to the last keyframe at or before `seconds`: its entries are
    /// queued and the clock is the keyframe's. The transport stays (the client
    /// keeps its connection); the game sees the keyframe's welcome as a fresh
    /// start of its view.
    double seek(double seconds);

    /// The recorded own pose at the playback's time, interpolated between the
    /// samples around it; nullopt before the first.
    std::optional<NetDemoPose> pose_at(double seconds) const;

private:
    std::vector<int> keyframes_;
    std::vector<int> poses_;
    std::size_t next_ = 0;
};

}  // namespace skynet::net
