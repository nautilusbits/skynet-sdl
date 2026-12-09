#pragma once

// Port of SkyNet.Game/Mods/ModelLod.cs: a mod model's levels of detail
// (docs/modding.md#levels-of-detail): NAME.lod1.glb, NAME.lod2.glb... beside
// NAME.glb, each coarser, drawn once the model's largest side covers less of
// the screen's height than its threshold.
//
//   screen  1.0 --- level 0 (NAME.glb) --- 0.25 --- level 1 (NAME.lod1.glb)
//            --- 0.08 --- level 2 ...
//   hysteresis 0.1: a crossed threshold holds until 0.25 * 1.1 going back, the
//   next is crossed at 0.08 * 0.9

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"

namespace retroeng {
class JsonItem;
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::mods {

/// A replacement model's levels of detail.
struct LodSettings {
    /// The most levels a model may have beside its own.
    static constexpr int max_levels = 3;
    /// The band's upper bound (0.5: the thresholds would cross).
    static constexpr float max_hysteresis = 0.5f;

    /// Per level from 1, the screen-height fraction below which it is drawn
    /// (descending, each in (0, 1]); empty: no levels.
    std::vector<float> screen;
    /// The band around a threshold a switch back must clear (0.1: ±10 %).
    float hysteresis = 0.0f;

    /// LOD1 at 25 % of the screen's height, LOD2 at 8 %, ±10 %.
    static LodSettings defaults();

    /// A level's file name without the extension: ("HUMMER", 1) ->
    /// "HUMMER.lod1".
    static std::string file_name(const std::string& name, int level);

    /// Whether the level `level` comes from the same mod as its model `main`
    /// (VFS paths): a lower mod's levels were made and placed for its own
    /// model (a T3 HK over skynet-hd's HK levels drew them ~30 times too
    /// big).
    static bool same_mod(const retroeng::VirtualFileSystem& files,
                         const std::string& main, const std::string& level);

    /// A sidecar's "lod": {"screen": [0.25, 0.08], "hysteresis": 0.1} (each
    /// key optional) or "off"; a bad value throws std::runtime_error (the C#
    /// FormatException).
    static LodSettings parse(const retroeng::JsonItem& value);
    static LodSettings parse(std::string_view json);

    /// A sidecar holding only "lod" (and "comment"): a robot template's
    /// NAME.robot.json; none: defaults().
    static LodSettings parse_file(std::string_view json);

    /// The level to draw at `fraction` of the screen's height, now drawing
    /// `current` (-1: none yet, no hysteresis). A threshold crossed (k <
    /// current) holds until the model grows past it by the band; the next is
    /// crossed only below it by the band.
    int pick(int current, float fraction) const;
};

/// Where the frame is seen from, for picking levels of detail: the eye and the
/// screen heights one world unit spans at distance 1 (1 / (2 tan(fovY / 2)));
/// default: none (level 0).
struct LodView {
    retroeng::Vec3 eye;
    float focus = 0.0f;

    /// The view of an eye with a vertical field of view of `fov_y` radians.
    static LodView of(const retroeng::Vec3& eye, float fov_y);

    /// The screen-height fraction a thing `size` across at `centre` covers; no
    /// view: +infinity (the finest level).
    float fraction(const retroeng::Vec3& centre, float size) const;
};

}  // namespace skynet::mods
