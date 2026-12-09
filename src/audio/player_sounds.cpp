#include "audio/player_sounds.h"

#include <cmath>

namespace skynet::audio {

void PlayerSounds::tick(float dt, float forward_speed, bool on_floor,
                        float vertical_speed, float landed_speed, bool wading,
                        bool submerged, std::vector<BodySound>& into) {
    if (landed_speed > landing_min_speed) {
        into.push_back(
            BodySound{landing()[static_cast<std::size_t>(surface_)],
                      SoundBank::DosOverlap::Skip});
    }

    if (forward_speed == 0.0f || !on_floor ||
        std::fabs(vertical_speed) > grounded_speed) {
        return;
    }

    const float before = phase_;
    const float after = before + forward_speed * phase_per_unit * dt;
    // Which half-stride marks it crossed (forwards or backwards): 0 is the
    // left foot, 1024 the right.
    const float half = stride_phase / 2.0f;
    const bool crossed_left =
        std::floor(before / stride_phase) != std::floor(after / stride_phase);
    const bool crossed_right =
        std::floor((before - half) / stride_phase) !=
        std::floor((after - half) / stride_phase);
    phase_ = after - std::floor(after / stride_phase) * stride_phase;
    if (submerged || !(crossed_left || crossed_right)) {
        return;
    }

    const bool left = crossed_left;
    const int id = wading ? (left ? left_wade : right_wade)
                          : (left ? left_foot() : right_foot())
                                [static_cast<std::size_t>(surface_)];
    into.push_back(BodySound{id, SoundBank::DosOverlap::Restart});
}

int PlayerSounds::pain_grunt(int draw) {
    const int last = static_cast<int>(pain_grunts().size()) - 1;
    int i = draw & 0xf;
    while (i > last) {
        i -= last;
    }

    return pain_grunts()[static_cast<std::size_t>(i)];
}

}  // namespace skynet::audio
