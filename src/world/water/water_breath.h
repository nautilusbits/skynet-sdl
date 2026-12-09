#pragma once

// Port of SkyNet.Game/Water/WaterBreath.cs: the held breath (SKYNET.EXE v1.01
// FUN_0012ea6b, every frame while the map has water). Its clock [0x38c00]
// counts 70 ticks a second (FUN_00124c63: + 0x460000 / period); the breath
// starts again at every frame above water ([0x50000] := clock). Going under:
// sound 0x73 (splash), the drown total [0x50008] zeroed and the vertical speed
// (v + 8) >> 4. Under: FUN_0012ec34 puffs 0x76 (bubbles2) at 0x97/0x400 per
// frame, and from 0x348 ticks (12 s) the total grows by dt x 0x5500 (85 points
// a second, 24.8) into FUN_00122b52 with no grunt, playing 0x74 (drown) at
// 0x15f/0x400 per frame. Coming up: 0x73, and 0x7a (getair2) after 0x23 ticks
// (0.5 s) under. The two chances are per DOS frame; here they are per second at
// DOS's 35 frames.

#include <memory>

#include "retroeng/core/sim_random.h"

namespace skynet::water {

/// What one frame under (or out of) water asks for.
struct BreathFrame {
    /// The head just went under: splash, and the fall slows to 1/16.
    bool went_under = false;
    /// The head just came out: splash, and `get_air` after a long dive.
    bool came_up = false;
    /// Coming up after a long dive: the gasp.
    bool get_air = false;
    /// Drowning points this frame (through the armour, no grunt).
    float damage = 0.0f;
    /// A bubbles sound puffs near the head.
    bool bubbles = false;
    /// The drowning sound, when it is not already playing.
    bool drown = false;
};

class WaterBreath {
public:
    static constexpr int splash_sound = 0x73;
    static constexpr int drown_sound = 0x74;
    static constexpr int bubbles_sound = 0x76;
    static constexpr int get_air_sound = 0x7a;
    static constexpr float ticks_per_second = 70.0f;
    /// 0x348 ticks of held breath (12.0 s).
    static constexpr float air_seconds = 0x348 / ticks_per_second;
    /// 0x23 ticks under before coming up gasps (0.5 s).
    static constexpr float gasp_seconds = 0x23 / ticks_per_second;
    /// 0x5500 / 256 points a second.
    static constexpr float drown_per_second = 0x5500 / 256.0f;
    /// The vertical speed as the head goes under: (v + 8) >> 4.
    static constexpr float under_speed_divisor = 16.0f;

    /// `random` drives the bubble and drown chances; when null the breath owns
    /// a generator seeded with 1.
    explicit WaterBreath(retroeng::SimRandom* random = nullptr)
        : owned_(random == nullptr ? std::make_unique<retroeng::SimRandom>(1)
                                   : nullptr),
          random_(random == nullptr ? owned_.get() : random) {}

    /// Seconds the head has been under.
    float under() const { return under_; }
    bool is_under() const { return under_water_; }

    /// Back to fresh air (a new map, a respawn).
    void reset() {
        under_water_ = false;
        under_ = 0.0f;
    }

    /// One frame of `dt` seconds with the head `under` water.
    BreathFrame tick(float dt, bool under);

private:
    static constexpr float dos_frames = 35.0f;
    static constexpr float bubble_chance = 0x97 / 1024.0f;
    static constexpr float drown_chance = 0x15f / 1024.0f;

    std::unique_ptr<retroeng::SimRandom> owned_;
    retroeng::SimRandom* random_ = nullptr;
    bool under_water_ = false;
    float under_ = 0.0f;
};

}  // namespace skynet::water
