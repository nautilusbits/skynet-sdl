#include "render/enhanced/lamp_shadows.h"

#include <algorithm>
#include <limits>

#include "retroeng/platform/display.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::render::PointLight;
using retroeng::render::ShadowQuality;
using retroeng::render::ShadowRole;

namespace {

constexpr int high_slots = 16;
/// An interior's High and Low: its lamps crowd a corridor, and each shadowed
/// one costs every wall pixel in its reach a lookup (MAP.231 at 3440x1440:
/// 8 lamps 11.5 ms a frame, 4 lamps 9.9 ms); the rest light unshadowed.
constexpr int interior_slots = 4;
constexpr int low_slots = 8;
constexpr float never = -std::numeric_limits<float>::infinity();

float brightest(const PointLight& light) {
    return std::max(light.colour.x, std::max(light.colour.y, light.colour.z));
}

}  // namespace

LampShadows::LampShadows(int cap)
    : cap_(cap), weapons_at_(static_cast<std::size_t>(cap), never),
      clock_(never) {
    held_.reserve(static_cast<std::size_t>(cap));
}

int LampShadows::slots_for(ShadowQuality quality, Site site) {
    int slots = 0;
    if (quality == ShadowQuality::High) {
        slots = high_slots;
    } else if (quality == ShadowQuality::Low) {
        slots = low_slots;
    }

    if (site == Site::Interior) {
        slots = std::min(slots, interior_slots);
    }

    const bool phone = retroeng::platform::os_info::current() ==
                       retroeng::platform::Os::Android;
    return phone ? slots / 2 : slots;
}

int LampShadows::flash_slots_for(ShadowQuality quality) {
    return quality == ShadowQuality::High ? 1 : 0;
}

float LampShadows::score(const PointLight& light, const Vec3& eye) {
    const float distance =
        std::max((light.position - eye).length(), close_share * light.range);
    const float reach = light.range / distance;
    return reach * reach * light.energy * brightest(light);
}

void LampShadows::mark(std::vector<PointLight>& lights, int first, int count,
                       const Vec3& eye, float seconds, ShadowQuality quality,
                       Site site) {
    const int slots = std::min(cap_, slots_for(quality, site));
    const int free = std::max(
        0, slots - weapon_reserve(lights, first, count, seconds, slots));
    rehold(lights, first, count, eye);

    // Fewer slots than held lamps: the weakest go.
    while (static_cast<int>(held_.size()) > free) {
        drop(weakest());
    }

    // Free slots: the best lamps not held; then one swap if a rival clearly
    // beats the weakest.
    while (static_cast<int>(held_.size()) < free) {
        const auto [i, s] = best(lights, first, count, eye);
        if (i < 0) {
            break;
        }
        hold(lights[static_cast<std::size_t>(i)], i, s);
    }

    if (!held_.empty()) {
        const auto [rival, rival_score] = best(lights, first, count, eye);
        if (rival >= 0) {
            const int w = weakest();
            if (rival_score >
                hysteresis * held_[static_cast<std::size_t>(w)].score) {
                drop(w);
                hold(lights[static_cast<std::size_t>(rival)], rival,
                     rival_score);
            }
        }
    }

    for (int i = first; i < first + count; ++i) {
        lights[static_cast<std::size_t>(i)].casts_shadow = holds(i);
    }
}

int LampShadows::weapon_reserve(const std::vector<PointLight>& lights,
                                int first, int count, float seconds,
                                int slots) {
    // A clock going back (a new map's) forgets the old.
    if (seconds < clock_) {
        std::fill(weapons_at_.begin(), weapons_at_.end(), never);
        held_.clear();
    }

    clock_ = seconds;
    int casters = 0;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        // A flash shadows in the engine's flash slots, not the lamps' (GitHub
        // #61).
        const PointLight& light = lights[static_cast<std::size_t>(i)];
        const bool weapon = (i < first || i >= first + count) &&
                            light.casts_shadow &&
                            light.shadow_role == ShadowRole::Lamp;
        casters += weapon ? 1 : 0;
    }

    int reserve = 0;
    for (int k = 0; k < slots; ++k) {
        if (casters > k) {
            weapons_at_[static_cast<std::size_t>(k)] = seconds;
        }

        reserve += seconds - weapons_at_[static_cast<std::size_t>(k)] <
                           weapon_hold_seconds
                       ? 1
                       : 0;
    }
    return reserve;
}

void LampShadows::rehold(const std::vector<PointLight>& lights, int first,
                         int count, const Vec3& eye) {
    // The held lamps among this frame's (by place and cone), scored; one gone
    // or dark loses its slot.
    for (int h = static_cast<int>(held_.size()) - 1; h >= 0; --h) {
        Held& held = held_[static_cast<std::size_t>(h)];
        held.index = -1;
        for (int i = first; i < first + count; ++i) {
            const PointLight& l = lights[static_cast<std::size_t>(i)];
            if (l.position == held.position &&
                l.spot_direction == held.spot && shines(l)) {
                held.index = i;
                held.score = score(l, eye);
                break;
            }
        }

        if (held.index < 0) {
            drop(h);
        }
    }
}

std::pair<int, float> LampShadows::best(const std::vector<PointLight>& lights,
                                        int first, int count,
                                        const Vec3& eye) const {
    int best_index = -1;
    float top = 0.0f;
    for (int i = first; i < first + count; ++i) {
        const PointLight& l = lights[static_cast<std::size_t>(i)];
        if (!shines(l) || holds(i)) {
            continue;
        }

        const float s = score(l, eye);
        if (s > top) {
            best_index = i;
            top = s;
        }
    }
    return {best_index, top};
}

bool LampShadows::holds(int index) const {
    return std::any_of(held_.begin(), held_.end(),
                       [index](const Held& h) { return h.index == index; });
}

int LampShadows::weakest() const {
    int w = 0;
    for (int h = 1; h < static_cast<int>(held_.size()); ++h) {
        if (held_[static_cast<std::size_t>(h)].score <
            held_[static_cast<std::size_t>(w)].score) {
            w = h;
        }
    }
    return w;
}

void LampShadows::hold(const PointLight& light, int index, float score) {
    held_.push_back(Held{light.position, light.spot_direction, index, score});
}

void LampShadows::drop(int h) {
    held_[static_cast<std::size_t>(h)] = held_.back();
    held_.pop_back();
}

bool LampShadows::shines(const PointLight& light) {
    return light.energy > 0.0f && light.range > 0.0f && brightest(light) > 0.0f;
}

}  // namespace skynet::enhanced
