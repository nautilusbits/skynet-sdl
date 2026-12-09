#pragma once

// The network demo a deathmatch records (docs/demos.md "Network demos"): the
// messages, this machine's player's own records, a keyframe when one is due.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "net/dm_bodies.h"
#include "net/dm_level.h"
#include "net/dm_link.h"
#include "net/net_demo.h"
#include "retroeng/core/math.h"
#include "retroeng/net/net_writer.h"

namespace retroeng {
class NetDemoData;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmRecording {
public:
    /// This machine's player, for a keyframe.
    struct Local {
        bool spawned = false;
        bool dead = false;
        std::optional<std::string> round_over;
        /// The map's state laid over its start.
        std::optional<LevelUpdate> overlay;
        float car_yaw = 0.0f;
        int weapon = 0;
    };

    /// Every one must outlive it.
    DmRecording(const campaign::GameSession& session, const DmLink& link,
                const DmBodies& bodies);
    ~DmRecording();
    DmRecording(const DmRecording&) = delete;
    DmRecording& operator=(const DmRecording&) = delete;

    bool under_way() const { return recorder_ != nullptr; }

    /// Starts recording to `path` as `name`; "" (or why not). `bot_seed`: the
    /// host's bots'.
    std::string start(std::string path, const formats::GameData* data,
                      const std::string& name,
                      const std::optional<int>& bot_seed, double now);
    /// Ends the recording (the caller writes it); null when none ran.
    std::unique_ptr<NetDemoRecorder> stop();

    /// The owner's clock.
    void set_clock(double now);

    /// A keyframe is due (the first as soon as the arena is up).
    bool keyframe_due() const;
    void keyframe(const Local& local, const std::string& name);

    void message(const std::uint8_t* data, std::size_t size);
    void fire(int weapon, const retroeng::Vec3& from,
              const retroeng::Vec3& dir);
    void hit(int victim, float points, int weapon);
    /// The own pose, when one is due.
    void pose(int flags, float car_yaw, int weapon);

private:
    std::vector<std::uint8_t> packed(const Local& local);
    std::vector<std::uint8_t> local_pose(int flags, float car_yaw, int weapon);
    NetDemoPlayerPose pose_of(const DmPlayer& who) const;

    const campaign::GameSession& session_;
    const DmLink& link_;
    const DmBodies& bodies_;
    std::unique_ptr<retroeng::NetDemoData> demo_;
    std::unique_ptr<NetDemoRecorder> recorder_;
    retroeng::net::NetWriter writer_;
};

}  // namespace skynet::net
