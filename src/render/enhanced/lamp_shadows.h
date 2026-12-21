#pragma once

// Port of SkyNet.Game/Enhanced/LampShadows.cs (aa887e47, GitHub #61): which
// map lamps cast shadows this frame
// (PointLight::casts_shadow). The engine shadows at most slots_for() lights a
// frame (Lighting::point_shadow_count) and keeps each one's still map (the
// Caster::Static level geometry) while it holds its slot, so the choice is
// sticky:
//
//   slots for lamps = slots_for(SHADOWS, site) - the blasts' shadowed lights
//                     (the most of the last weapon_hold_seconds)
//   the soldier's flash: its own slot past these (flash_slots_for, a
//                     ShadowRole::Flash)
//   score = (range / max(distance, close_share * range))^2 * energy
//           * max colour                              (the engine's own rank)
//   held lamps stay while they shine; a rival takes the weakest one's slot
//   only above hysteresis x its score
//
// SHADOWS Off: none. Low and High both: a still map costs nothing a frame once
// drawn; a slot changing hands fades over fade_seconds (the engine's
// Lighting::point_shadow_fade).

#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/point_light.h"

namespace skynet::enhanced {

class LampShadows {
public:
    /// Where the lamps shine: an interior (no sun) or outdoors.
    enum class Site { Interior, Outdoor };

    /// A shadow fading in or out when its lamp gains or loses a slot (s).
    static constexpr float fade_seconds = 0.3f;
    /// A rival's score over the held lamp's that takes its slot (2: about
    /// 1.4 x nearer).
    static constexpr float hysteresis = 2.0f;
    /// A slot stays the weapons' this long after their last shadowed light
    /// (the flash between shots).
    static constexpr float weapon_hold_seconds = 1.0f;
    /// A gone flash's slot held for the burst's next shot (seconds; an UZI
    /// fires ~0.23 s apart, its flash lives 0.08 s).
    static constexpr float flash_hold_seconds = 0.15f;
    /// Nearer than this share of its range a lamp scores as if this far (the
    /// eye inside its pool).
    static constexpr float close_share = 0.25f;

    /// `cap`: the most slots it ever hands out.
    explicit LampShadows(
        int cap = retroeng::render::Lighting::most_point_shadows);

    /// The engine's shadowed point lights for SHADOWS: High 16 outdoors, Low
    /// 8, at most 4 in an interior (a phone half; each slot costs 1.5 MB at
    /// Low, 6 MB at High, its still map as much again).
    static int slots_for(retroeng::render::ShadowQuality quality, Site site);

    /// The engine's slots kept for the soldier's flash
    /// (Lighting::flash_shadow_slots): one at High, where it shadows
    /// (GameLights::append), else none.
    static int flash_slots_for(retroeng::render::ShadowQuality quality);

    /// A lamp's rank for an eye at `eye`.
    static float score(const retroeng::render::PointLight& light,
                       const retroeng::Vec3& eye);

    /// Sets casts_shadow on the lamps `first` to `first + count` of `lights`
    /// that hold a slot for `eye` at `seconds` at `site`; the others'
    /// shadowed lights (weapons) keep theirs.
    void mark(std::vector<retroeng::render::PointLight>& lights, int first,
              int count, const retroeng::Vec3& eye, float seconds,
              retroeng::render::ShadowQuality quality, Site site);

private:
    struct Held {
        retroeng::Vec3 position;
        retroeng::Vec3 spot;
        /// Its index among this frame's lights (-1: not found yet).
        int index = -1;
        float score = 0.0f;
    };

    int weapon_reserve(const std::vector<retroeng::render::PointLight>& lights,
                       int first, int count, float seconds, int slots);
    void rehold(const std::vector<retroeng::render::PointLight>& lights,
                int first, int count, const retroeng::Vec3& eye);
    /// The best lamp not held (index -1: none) and its score.
    std::pair<int, float> best(
        const std::vector<retroeng::render::PointLight>& lights, int first,
        int count, const retroeng::Vec3& eye) const;
    bool holds(int index) const;
    int weakest() const;
    void hold(const retroeng::render::PointLight& light, int index,
              float score);
    /// Removes slot `h`, the last moved into its place.
    void drop(int h);
    static bool shines(const retroeng::render::PointLight& light);

    int cap_;
    std::vector<Held> held_;
    /// When the weapons last shadowed at least k + 1 lights (s; -inf: never).
    std::vector<float> weapons_at_;
    float clock_;
};

}  // namespace skynet::enhanced
