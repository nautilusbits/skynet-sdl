#pragma once

// The level behaviour's effects, routed to whatever map is current.

#include <functional>
#include <optional>
#include <string>

#include "gameplay/campaign/destruction_table.h"
#include "world/behaviour/behaviour_events.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::audio {
class SoundBank;
}

namespace skynet::player {
class PlayerController;
}

namespace skynet::weapons {
class WeaponSystem;
}

namespace skynet::campaign {

class LevelPickups;
class LevelTargets;
class MapRobots;
class MapStates;
class MessageTyping;
struct Pilot;
class MissionEnd;
class SessionReport;
class SessionSounds;
class SessionTexts;
struct DeathmatchHooks;

class BehaviourBridge : public behaviour::BehaviourListener {
public:
    /// An objective's sound (0x137fd0).
    static constexpr int objective_sound = 0x51;
    /// A wreck's stage blast and a destruction's blasts: their size, and how
    /// high over the record's origin a destruction's sound and radial blast go
    /// off.
    static constexpr float stage_blast_radius = 120.0f;
    static constexpr float destroy_blast_radius = 190.0f;
    static constexpr float blast_lift = 60.0f;

    /// What the effects reach; all outlive the bridge's calls.
    struct Parts {
        const player::PlayerController& player;
        weapons::WeaponSystem& weapons;
        MapStates& maps;
        MapRobots& robots;
        LevelTargets& targets;
        LevelPickups& pickups;
        SessionSounds& sounds;
        const SessionTexts& texts;
        const SessionReport& report;
        MessageTyping& typing;
        /// Whose name and callsign a message's #N and #C are.
        const Pilot& pilot;
        MissionEnd& end;
        const DeathmatchHooks& hooks;
        const bool& deathmatch;
        const float& clock;
        retroeng::SimRandom& random;
        retroeng::SimRandom& cosmetic;
    };

    /// `failed`: act 0x2B.
    BehaviourBridge(const Parts& parts, std::function<void()> failed);

    /// The exit taken this tick, the first one; taken out.
    std::optional<behaviour::ExitRequest> take_exit();
    bool exit_pending() const noexcept { return exit_.has_value(); }

    void sound(int source, int sound_id, const retroeng::Vec3& at) override;
    void voice(int source, int voice_id, const retroeng::Vec3& at) override;
    void loop_start(int source, int sound_id,
                    const retroeng::Vec3& at) override;
    void loop_stop(int source) override;
    void hint(int source, int index, const std::string& text) override;
    void objective(int source, int index, int left,
                   const std::string& text) override;
    void mission_complete() override;
    void mission_failed(int source) override;
    void exit(const behaviour::ExitRequest& request) override;
    /// A TRANSFRM.PRS wreck stepped a stage. Handler 0x120833 (v1.01):
    /// while the record still has hit points, a blast of bank 358 at it and
    /// one of explosions 33..36; a wreck a chain breaks (no hit points:
    /// MAP.248's wall) only changes its mesh.
    void stage(int source, int stage, int stages) override;
    /// The hit points ran out (FUN_00124793, v1.01): the destruction type's
    /// blasts and sound, the object's own radial blast (the link record's
    /// i16, which is how a row of cars goes up one after another), then its
    /// drop.
    void destroyed(const behaviour::DestroyEvent& e) override;
    void spawn(int source, int param) override;
    void water(int source, float target, bool absolute) override;

private:
    /// The effects on the viewer's side of the model.
    void show_blast(const behaviour::DestroyEvent& e,
                    const DestructionTable::Blast& blast);
    void blast_sound(int sound, const retroeng::Vec3& at);

    Parts parts_;
    std::function<void()> failed_;
    DestructionTable destruction_;
    std::optional<behaviour::ExitRequest> exit_;
};

}  // namespace skynet::campaign
