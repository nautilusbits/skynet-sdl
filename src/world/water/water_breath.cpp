#include "world/water/water_breath.h"

namespace skynet::water {

BreathFrame WaterBreath::tick(float dt, bool under) {
    if (!under) {
        const bool came_up = under_water_;
        const bool gasp = came_up && under_ >= gasp_seconds;
        reset();
        return BreathFrame{false, came_up, gasp, 0.0f, false, false};
    }

    if (!under_water_) {
        under_water_ = true;
        under_ = 0.0f;
        return BreathFrame{true, false, false, 0.0f, false, false};
    }

    under_ += dt;
    const bool bubbles =
        random_->next_single() < bubble_chance * dos_frames * dt;
    if (under_ < air_seconds) {
        return BreathFrame{false, false, false, 0.0f, bubbles, false};
    }

    const bool drown =
        random_->next_single() < drown_chance * dos_frames * dt;
    return BreathFrame{false, false, false, drown_per_second * dt, bubbles,
                       drown};
}

}  // namespace skynet::water
