#pragma once

// Port of SkyNet.Game/Demos/SessionHash.cs: the per-tick state hash of a
// GameSession, in components so a desync says where it is: the soldier and his
// ride, the weapons (kit, cooldowns, shots in flight), the robots and their
// wreckage, the level behaviour, the simulation generator, and the session
// (mission, map, phase, counter, pickups, drops, clock). A few probes (where
// the soldier stands, his health) are stored beside the hashes so a desync can
// show the values. Cosmetic state (effects, impact sparks, sounds, the cosmetic
// generator) is left out on purpose.

#include <array>
#include <cstdint>
#include <string>

namespace skynet::campaign {
class GameSession;
}

namespace skynet::demos {

class SessionHash {
public:
    static constexpr int component_count = 6;
    static constexpr int probe_count = 6;

    /// "player", "weapons", "robots", "level", "random", "session".
    static const std::array<std::string, component_count>& components();

    /// "x", "y", "z", "yaw", "health", "armour".
    static const std::array<std::string, probe_count>& probe_names();

    /// Fills `hashes` (components()) and `probes` (probe_names()).
    static void compute(campaign::GameSession& session,
                        std::array<std::uint32_t, component_count>& hashes,
                        std::array<float, probe_count>& probes);

    /// All components folded into one word (a run's fingerprint).
    static std::uint64_t fingerprint(campaign::GameSession& session);
};

}  // namespace skynet::demos
