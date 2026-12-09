#pragma once

// The server's level blasts.

#include "retroeng/core/math.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmLevelServer;
class DmServer;

/// A server's level blasts: a destroyed record's radial blast strikes the
/// records as the campaign's does and every body through the server's
/// rules, credited to whoever broke the record; the avatars and this
/// machine's soldier are left to the server's hits.
void own_level_blasts(campaign::GameSession& session, DmLevelServer& level,
                      DmServer& server);

/// No level geometry between a blast and a body (the broken record's own
/// triangles excepted).
bool line_clear(retroeng::physics::CollisionWorld& world,
                const retroeng::Vec3& from, const retroeng::Vec3& to,
                int source);

}  // namespace skynet::net
