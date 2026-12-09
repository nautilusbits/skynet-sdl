#pragma once

// A network demo's playback on this machine: the recording player's own records
// and body, and the camera (the session's player, flying with no collision).

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "net/chase_camera.h"
#include "net/dm_avatar.h"
#include "net/dm_bodies.h"
#include "net/dm_link.h"
#include "net/dm_net_lines.h"
#include "net/net_demo.h"
#include "retroeng/core/math.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmDemoView {
public:
    /// The player's own eye, behind a player, or flying free.
    enum class Camera { FirstPerson, Chase, Free };

    /// The recording player's state, as recorded.
    struct State {
        bool spawned = false;
        float health = 0.0f;
        float armour = 0.0f;
        bool dead = false;
    };

    /// Every one must outlive it.
    DmDemoView(campaign::GameSession& session, const DmLink& link,
               const DmBodies& bodies, DmNetLines& lines,
               NetDemoPlayer& player);

    DmDemoView(const DmDemoView&) = delete;
    DmDemoView& operator=(const DmDemoView&) = delete;

    /// How the view follows.
    Camera camera = Camera::FirstPerson;

    NetDemoPlayer& player() const { return player_; }
    /// The player the camera follows.
    int follow() const { return follow_; }
    /// The view is the recording player's own.
    bool own_view() const;
    /// The body not drawn because the camera is in its head.
    int hidden() const;
    /// The recording player's body, drawn when the camera is not its own eye;
    /// null: none.
    const DmAvatar* body() const { return self_.get(); }
    /// A fresh start of the view (a seek).
    void forget_body() { self_.reset(); }

    /// Follows the next (or, `step` -1, the previous) player; returns the name.
    std::string follow_next(int step);
    /// Follows player `id`; false when nobody of that id plays.
    bool follow_player(int id);
    /// Follows the next player driving `mode` (a jeep, an HK); false: nobody.
    bool follow_rider(missions::VehicleMode mode);

    /// The own records that came due (after this step's messages): `state` gets
    /// the state, `fired` goes before a shot is drawn.
    void take_local(const std::function<void(const State&)>& state,
                    const std::function<void()>& fired);

    /// The seat the recording player has.
    enum class Seat { None, Foot, Vehicle };
    /// The recording player's body and weapon from its poses, then the camera.
    void step(float seconds, Seat seat);

private:
    /// Where the camera looks from.
    struct Eye {
        retroeng::Vec3 feet;
        float yaw = 0.0f;
        float pitch = 0.0f;
        float eye = 0.0f;
        missions::VehicleMode seat = missions::VehicleMode::Foot;
    };

    void pose_body(const NetDemoPose& own, Seat seat);
    std::optional<Eye> target(const std::optional<NetDemoPose>& pose) const;
    void place(const Eye& at, float seconds);
    /// Logs who gets in or out (where a demo's vehicles are, for cutting).
    void log_seats();

    campaign::GameSession& session_;
    const DmLink& link_;
    const DmBodies& bodies_;
    DmNetLines& lines_;
    NetDemoPlayer& player_;
    int follow_ = 0;
    std::unique_ptr<DmAvatar> self_;
    ChaseCamera chase_;
    std::map<int, missions::VehicleMode> seats_;
};

}  // namespace skynet::net
