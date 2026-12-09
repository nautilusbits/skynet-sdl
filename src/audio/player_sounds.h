#pragma once

// Port of SkyNet.Game/Audio/PlayerSounds.cs: the soldier's footsteps and
// landings as SKYNET.EXE v1.01 plays them (FUN_0012b18c, the walk).
//
//   - The ground's sound is the MAP's, not the face's: the maptype (marker type
//     6) picks a row of the music table (VA 0x4fbf9, 0x24 bytes a row), whose
//     first word is the surface, and FUN_0012c133 copies that surface's three
//     sounds out of the tables at 0x4d150 (landing), 0x4d160 (left foot) and
//     0x4d170 (right foot). Surfaces: 0 ground (jmpcon, lfwgrv/rfwgrv), 1 metal
//     (jmpmet, lfwmet/rfwmet), 2 wood (jmpwod, lfwwod/rfwwod), 3 sewer (jmpsew,
//     lfwsew/rfwsew).
//   - A step: a phase of 2048 a stride advances by the forward speed x 10 per
//     second (sideways speed does not count) while the soldier is on the ground
//     (vertical speed within 5 u/s); the left foot sounds when it passes 0, the
//     right when it passes 1024, each restarting itself (flags 6). Wading the
//     feet sound leftwatr/rightwtr; under water there are none.
//   - A landing faster than 100 u/s plays the surface's landing sound (flags 2:
//     not over itself). A jump makes no sound when it starts (FUN_0012be58).
//   - A hit the soldier lives through grunts one of grunt1/2/5/6 (list 0x39187,
//     FUN_00122b52), not over itself; his death is grunt9 (death_grunt).
//
// The phase is cosmetic state: it is not saved or hashed and draws no random
// numbers.

#include <array>
#include <vector>

#include "audio/sound_bank.h"

namespace skynet::audio {

/// A sound the soldier's own body makes this tick (2D, DOS's volume and pitch).
struct BodySound {
    int id = 0;
    SoundBank::DosOverlap overlap = SoundBank::DosOverlap::Always;
};

class PlayerSounds {
public:
    static constexpr int ground = 0;
    static constexpr int metal = 1;
    static constexpr int wood = 2;
    static constexpr int sewer = 3;

    /// The music table's surface word per maptype (v1.01 0x4fbf9 + row x 0x24).
    static const std::array<int, 12>& surface_by_map_type() {
        static const std::array<int, 12> surfaces{0, 1, 3, 2, 1, 1,
                                                  1, 0, 0, 1, 0, 2};
        return surfaces;
    }

    /// Landing sound per surface (0x4d150).
    static const std::array<int, 4>& landing() {
        static const std::array<int, 4> ids{23, 24, 25, 86};
        return ids;
    }

    /// Left foot per surface (0x4d160).
    static const std::array<int, 4>& left_foot() {
        static const std::array<int, 4> ids{70, 74, 72, 84};
        return ids;
    }

    /// Right foot per surface (0x4d170).
    static const std::array<int, 4>& right_foot() {
        static const std::array<int, 4> ids{71, 75, 73, 85};
        return ids;
    }

    static constexpr int left_wade = 0x7b;
    static constexpr int right_wade = 0x7c;

    /// The pain grunts (list 0x39187: a count, then the ids).
    static const std::array<int, 4>& pain_grunts() {
        static const std::array<int, 4> ids{18, 101, 104, 105};
        return ids;
    }

    static constexpr int death_grunt = 108;
    /// A landing slower than this is silent (0x6400 in DOS's 8.8 speed).
    static constexpr float landing_min_speed = 100.0f;
    /// Feet count as on the ground within this vertical speed (0x500 in 8.8).
    static constexpr float grounded_speed = 5.0f;
    static constexpr int stride_phase = 2048;
    static constexpr float phase_per_unit = 10.0f;

    /// The map's surface (ground..sewer).
    int surface() const { return surface_; }
    void set_surface(int value) { surface_ = value; }

    /// Where the stride is (0..2048).
    float phase() const { return phase_; }

    /// The surface of a maptype; out of the table's range: the ground (maptype
    /// 0's).
    static int surface_of(int map_type) {
        return surface_by_map_type()[map_type >= 0 &&
                                             map_type < static_cast<int>(
                                                            surface_by_map_type()
                                                                .size())
                                         ? static_cast<std::size_t>(map_type)
                                         : 0];
    }

    /// A new map: its surface, the stride from its start.
    void enter(int map_type) {
        surface_ = surface_of(map_type);
        phase_ = 0.0f;
    }

    /// One tick of the soldier on foot. `forward_speed` is the horizontal speed
    /// along the heading (negative backing up), `vertical_speed` the body's (0
    /// on a floor), `landed_speed` the fall speed of a landing this tick (0
    /// none). The sounds to play go into `into`.
    void tick(float dt, float forward_speed, bool on_floor,
              float vertical_speed, float landed_speed, bool wading,
              bool submerged, std::vector<BodySound>& into);

    /// The pain grunt for a draw of the cosmetic generator (0 <= draw < 16,
    /// DOS's rand & 0xf folded into the list as FUN_00122b52 folds it).
    static int pain_grunt(int draw);

private:
    int surface_ = ground;
    float phase_ = 0.0f;
};

}  // namespace skynet::audio
