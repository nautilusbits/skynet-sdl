#pragma once

// The sounds a session keeps track of: the map's ambient loops, the soldier's
// steps and pain, and the one-shots that must not overlap themselves. Nothing
// the simulation reads; silent without a sound bank.

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "retroeng/core/math.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::formats {
class MapFile;
}

namespace skynet::player {
class PlayerController;
}

namespace skynet::campaign {

class SessionSounds {
public:
    /// v1.01 0x4ce00: a sprite picture (bank * 128 + record) -> its looping
    /// sound (the burning sprites FUN_0012a900 starts).
    static const std::map<int, int>& sprite_sounds();

    /// `bank` may be null.
    explicit SessionSounds(audio::SoundBank* bank) : bank_(bank) {}

    audio::SoundBank* bank() const noexcept { return bank_; }
    /// The soldier's steps and landings (cosmetic).
    audio::PlayerSounds& body() noexcept { return body_; }

    void start_loop(int source, int id, const retroeng::Vec3& at);
    void stop_loop(int source);
    void stop_loops();
    /// The burning sprites' loops: at a map's start FUN_0012a900 (v1.01) turns
    /// every sprite with no act whose picture is in the table at 0x4ce00 into a
    /// 0xEE node playing that table's sound (fire.raw 63 or its quieter copy
    /// 83). They are the map's own, so they are not saved.
    void start_sprite_loops(const formats::MapFile& map);

    /// The soldier's own sounds this tick: steps, a landing (DOS's
    /// FUN_0012b18c). Cosmetic: the stride runs with or without a sound bank
    /// and changes nothing in the game.
    void walk(const player::PlayerController& player, float dt);
    /// A pain grunt, picked with `cosmetic`.
    void grunt(retroeng::SimRandom& cosmetic);
    /// A sound unless the same one still plays at `clock` (FUN_0012eee2's
    /// test); in the head without `at`.
    void once(int id, float clock,
              const std::optional<retroeng::Vec3>& at = std::nullopt);
    /// The session's clock starts from 0.
    void reset_clock() { until_.clear(); }

private:
    audio::SoundBank* bank_;
    audio::PlayerSounds body_;
    std::vector<audio::BodySound> body_sounds_;
    std::map<int, std::unique_ptr<audio::SoundBank::LoopHandle>> loops_;
    std::map<int, float> until_;
};

}  // namespace skynet::campaign
