#pragma once

// What a deathmatch lays over this machine's view: the centre line, the wash of
// a hit, the death view.

#include <optional>
#include <string>

namespace skynet::net {

class DmScreen {
public:
    /// fly_camera.gd's death view: the eye sinks to 14 in half a second, the
    /// head tips 0.35 rad and looks 0.22 rad down.
    static constexpr float death_eye = 14.0f;
    static constexpr float death_fall = 0.5f;
    static constexpr float death_roll = 0.35f;
    static constexpr float death_pitch = -0.22f;

    /// The death view over the soldier's own: the eye above the feet, the pitch
    /// and the roll.
    struct DeathPose {
        float eye = 0.0f;
        float pitch = 0.0f;
        float roll = 0.0f;
    };

    /// The centre line ("KILLED BY …", "NEW ROUND", "NEXT LIFE: …"); null when
    /// none.
    std::optional<std::string> centre(double now) const;
    void show_centre(std::string text, double seconds, double now);
    void clear_centre();

    /// The red wash of a hit (0..1), fading at 2 a second.
    float hit_flash() const { return hit_flash_; }
    void hit();
    void fade(float seconds);

    bool dead() const { return died_at_.has_value(); }
    /// Dead since now (a second death keeps the first's time).
    void die(double now);
    /// Dead long since: lying on the floor.
    void lie(double now) { died_at_ = now - death_fall; }
    void revive() { died_at_.reset(); }
    /// The death view's progress (0 alive, up to 1 lying on the floor).
    float death_view(double now) const;
    /// The soldier's own `eye` and `pitch` at `progress` of the death view.
    static DeathPose death_pose(float progress, float eye, float pitch);

private:
    std::optional<double> died_at_;
    std::string centre_text_;
    double centre_until_ = 0.0;
    float hit_flash_ = 0.0f;
};

}  // namespace skynet::net
