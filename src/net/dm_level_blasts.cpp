#include "net/dm_level_blasts.h"

#include <string>

#include "gameplay/campaign/game_session.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_avatar.h"
#include "net/dm_level.h"
#include "net/dm_server.h"
#include "net/dm_text.h"
#include "retroeng/core/log.h"
#include "retroeng/physics/collision_world.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::net {

using retroeng::Vec3;

void own_level_blasts(campaign::GameSession& session, DmLevelServer& level,
                      DmServer& server) {
    session.deathmatch_hooks.level_blast = [&session, &level, &server](
                                               int source, const Vec3& at,
                                               float strength) {
        behaviour::LevelBehaviour& behaviour = level.behaviour();
        const int culprit = behaviour.breaker_of(source);
        behaviour.run_as(culprit, [&session, &at, strength]() {
            session.weapons().blast_at(
                at, strength, nullptr, -1, [&session](Damageable& target) {
                    return dynamic_cast<DmAvatar*>(&target) != nullptr ||
                           &target == session.weapons().player;
                });
        });
        for (const DmLevelServer::Struck& struck : level.blast(
                 server, source, at, strength,
                 [&session, source](const Vec3& from, const Vec3& to) {
                     return line_clear(session.world(), from, to, source);
                 })) {
            retroeng::Log::info(
                "Net", "level blast of " + dm_text::hex5(source) +
                           " (broken by " + std::to_string(culprit) +
                           ") hit player " + std::to_string(struck.victim) +
                           " for " + dm_text::num0(struck.points));
        }
    };
}

bool line_clear(retroeng::physics::CollisionWorld& world, const Vec3& from,
                const Vec3& to, int source) {
    const Vec3 delta = to - from;
    const float length = delta.length();
    if (length < 1.0f) {
        return true;
    }
    retroeng::physics::Hit hit;
    return !world.raycast(from, delta / length, length - 1.0f, hit) ||
           hit.owner == source;
}

}  // namespace skynet::net
