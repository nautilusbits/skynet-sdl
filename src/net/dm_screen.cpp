#include "net/dm_screen.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace skynet::net {

namespace {

constexpr float hit_wash = 0.35f;

}  // namespace

std::optional<std::string> DmScreen::centre(double now) const {
    if (!centre_text_.empty() && now < centre_until_) {
        return centre_text_;
    }
    return std::nullopt;
}

void DmScreen::show_centre(std::string text, double seconds, double now) {
    centre_text_ = std::move(text);
    centre_until_ = now + seconds;
}

void DmScreen::clear_centre() {
    centre_text_.clear();
    centre_until_ = 0.0;
}

void DmScreen::hit() { hit_flash_ = hit_wash; }

void DmScreen::fade(float seconds) {
    hit_flash_ = std::max(0.0f, hit_flash_ - seconds * 2.0f);
}

void DmScreen::die(double now) {
    if (!died_at_) {
        died_at_ = now;
    }
}

float DmScreen::death_view(double now) const {
    if (!died_at_.has_value()) {
        return 0.0f;
    }
    const float t = std::clamp(
        static_cast<float>(now - *died_at_) / death_fall, 0.0f, 1.0f);
    return 1.0f - std::pow(1.0f - t, 1.0f / 0.45f);
}

DmScreen::DeathPose DmScreen::death_pose(float progress, float eye,
                                         float pitch) {
    return DeathPose{eye + (death_eye - eye) * progress,
                     pitch + (death_pitch - pitch) * progress,
                     death_roll * progress};
}

}  // namespace skynet::net
