#pragma once

// Port of SkyNet.Game/Weapons/ViewModelMotion.cs: how a 3D gun in hand moves,
// from the state the DOS art's animation keeps (ViewModelAnimation), without a
// GPU. Its space is the camera's: world units, x right, y up, ahead -Z. A shot
// kicks the gun back and its muzzle up, fast in and eased out over the shot's
// animation (kick()); the pipe swings across and down instead; a throw lowers
// it as it lowers the art (dip_drop); it sways a little at rest.

#include "retroeng/core/math.h"
#include "gameplay/hud/hud_layout.h"

namespace skynet::weapons {
struct ViewModelSidecar;
}  // namespace skynet::weapons

namespace skynet::weapons {

class ViewModelMotion {
public:
    /// The longest side of a model whose sidecar's scale is 0 (world units:
    /// about 40 cm).
    static constexpr float fit_length = 16.0f;
    /// How far a throw lowers the gun at its lowest (world units).
    static constexpr float dip_drop = 10.0f;
    /// Where in the shot's animation (0..1) the kick peaks.
    static constexpr float kick_peak = 0.15f;
    /// How much of a shot shows the flash when the art has no fire frames to
    /// time it.
    static constexpr float one_frame_flash = 0.5f;
    /// The flattest shot line (sideways per down) a lowered gun follows.
    static constexpr float max_slide = 2.0f;

    /// What the motion reads for one frame.
    struct Input {
        /// The shot's animation, 0..1; -1 none.
        float fire = -1.0f;
        /// 0 rest .. 1 lowest.
        float throw_dip = 0.0f;
        /// Seconds, for the sway.
        float clock = 0.0f;
        /// The pipe: a shot is a swing.
        bool melee = false;
    };

    static const Input& rest();

    /// The frame a gun is drawn on: its aspect, how far below the view centre
    /// the panel's top is (a share of the frame's height: half the view above
    /// the panel), and the tangent of half the projection's vertical field of
    /// view.
    struct Frame {
        float aspect = 4.0f / 3.0f;
        float gap = 0.0f;
        float tan_half_fov_y = 0.0f;

        /// The frame the sidecar's offset is for: 4:3, the classic panel, the
        /// game's 70 degrees.
        static Frame reference();

        /// A `width` x `height` frame with `style`'s panel.
        static Frame of(int width, int height, hud::HudStyle style,
                        float tan_half_fov_y);
    };

    /// The kick of a shot `fire` through its animation: 0 -> 1 at kick_peak,
    /// then eased back to 0 at the end; 0 when none plays.
    static float kick(float fire);

    /// How far (world units, up) a gun `depth` units ahead moves on `frame` to
    /// keep its place above the panel as on the reference frame.
    static float panel_lift(const Frame& frame, float depth);

    /// Whether a shot's DOS flash shows at the muzzle: on its first fire frame,
    /// or for a gun whose art has none (frame 0 while `fire` runs) in the
    /// shot's first half; the pipe has none.
    static bool flashes(int frame, float fire, bool melee);

    /// The model's space to the camera's (row vectors): its box centre to the
    /// origin, sized (the sidecar's scale, or fit_length), turned (the
    /// sidecar's rotation), moved (kick or swing about the pivot, throw dip,
    /// sway), placed at the sidecar's offset for `frame` (the reference frame
    /// when null): its aspect's offset when the sidecar has an offset_wide,
    /// else its offset lifted by as much as the panel's top moved against the
    /// view centre, sideways too along the line of `shot` (the weapon's muzzle
    /// offset, x right, y down).
    static retroeng::Mat4 local(const weapons::ViewModelSidecar& sidecar,
                                const std::pair<retroeng::Vec3,
                                                retroeng::Vec3>& box,
                                const Input& input,
                                const Frame& frame = Frame::reference(),
                                retroeng::Vec2 shot = retroeng::Vec2{});
};

}  // namespace skynet::weapons
