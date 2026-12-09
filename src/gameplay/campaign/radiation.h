#pragma once

// Port of SkyNet.Game/Campaign/Radiation.cs: a map's radiation (SKYNET.EXE
// v1.01). At map load FUN_0013b949 lists every marker 4 with a strength
// (sub+2 > 0) and FUN_0013b99f takes the first marker 8 as a floor: Y and dose
// (sub+2). Every frame FUN_0013ba9a measures the dose at the eye lowered by
// half the eye height (FUN_0013b9e0), hurts the soldier by it (FUN_00122b52,
// no grunt: the hit flash stays red) and plays sound 19, or 20 from `danger`
// on. Per source, in DOS integer units:
//
//   skip when 3/4 x rough distance (0x14d794: max + others / 4) > strength
//   r = strength - exact distance (0x14d775); skip when r <= 0
//   sum += min(r x 50, 0x3200)            dose = (sum + 0x80) >> 8   (<= 50 a source)
//   at or above the floor marker: dose += its dose
//   HP a frame = max(1, round(dose x seconds))

#include <optional>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet::campaign {

class Radiation {
public:
    static constexpr int source_marker = 4;
    static constexpr int floor_marker = 8;
    /// The Geiger sounds (FUN_0012ef06 0x13 / 0x14).
    static constexpr int sound_low = 0x13;
    static constexpr int sound_high = 0x14;
    /// From this dose on: the high sound and RADCOUNT's DANGER frame.
    static constexpr int danger = 35;

    /// The radiation of `map`; nullopt when it has none.
    static std::optional<Radiation> find(const formats::MapFile& map);

    /// The dose a second at `eye` (world axes, Y up) of a soldier whose eye
    /// stands `eye_height` over his feet.
    int dose(const retroeng::Vec3& eye, float eye_height) const;

    /// The hit points `dose` takes in a frame of `seconds`.
    static float points(int dose, float seconds);

private:
    struct Source {
        // DOS axes (Y down).
        retroeng::Vec3 at;
        int strength = 0;
    };

    Radiation(std::vector<Source> sources, float floor_y, int floor_dose)
        : sources_(std::move(sources)),
          floor_y_(floor_y),
          floor_dose_(floor_dose) {}

    std::vector<Source> sources_;
    float floor_y_ = 0.0f;
    int floor_dose_ = 0;
};

}  // namespace skynet::campaign
