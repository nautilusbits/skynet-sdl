#pragma once

// The other players' bodies on this machine: placed by their poses, sphere
// targets of its weapons, in its soldier's way.

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "net/dm_avatar.h"
#include "net/dm_link.h"
#include "net/dm_state.h"
#include "retroeng/core/math.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmBodies {
public:
    /// What this machine's weapons struck a body with.
    using Hit = std::function<void(DmAvatar&, float)>;

    /// The session and the link must outlive it.
    DmBodies(campaign::GameSession& session, const DmLink& link, Hit hit);

    DmBodies(const DmBodies&) = delete;
    DmBodies& operator=(const DmBodies&) = delete;

    const std::map<int, DmAvatar>& all() const { return avatars_; }
    /// Null: none of that id.
    DmAvatar* find(int id);
    const DmAvatar* find(int id) const;
    /// The bodies, by id.
    std::vector<const DmAvatar*> list() const;

    /// Body `id`, made when there is none (this machine's player has a
    /// throwaway one).
    DmAvatar& ensure(int id);
    void remove(int id);
    void clear();
    /// The roster's bodies as a welcome places them.
    void place_roster();

    /// One frame of every body.
    void step(float seconds);
    /// A pose from the owner.
    void pose(int id, const retroeng::Vec3& pos, float yaw, float pitch,
              int flags, float car_yaw);
    /// The server gave player `id` class `cls`.
    void wear(int id, DmClass cls);

    /// Where the soldier (on foot) may go: the bodies block him as his blocks
    /// theirs.
    retroeng::Vec3 block(const retroeng::Vec3& before,
                         const retroeng::Vec3& after) const;

private:
    campaign::GameSession& session_;
    const DmLink& link_;
    Hit hit_;
    std::map<int, DmAvatar> avatars_;
    /// ensure() of the local player (never in the arena).
    std::unique_ptr<DmAvatar> scratch_;
};

}  // namespace skynet::net
