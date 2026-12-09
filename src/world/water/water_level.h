#pragma once

// Port of SkyNet.Game/Water/WaterLevel.cs: a map's water surface (SKYNET.EXE
// v1.01). FUN_00120f85 at map load: marker type 103, else 104, gives the
// surface at the marker's Y - 0x10 (DOS Y down: 16 units above it) and picks
// the look -- 103: HAZE.005 row 8, span routine 0x1587a0, glide 0x1000
// (16 u/s); 104: HAZE.006 row 3, span routine 0x15dc00, glide 0x800 (8 u/s).
// The fine level is [0x38908] (24.8), its target [0x3890c]. Acts 0xD6-0xDA
// (handler 0x121160) move the target: 0xD6 to the entity's own Y, the others
// by a delta; FUN_00121083 glides the level towards it every frame. World
// axes are the port's: Y up (world Y = -DOS Y).

#include <optional>

namespace skynet::formats {
class MapFile;
}

namespace skynet::water {

class WaterLevel {
public:
    static constexpr int marker_clear = 103;
    static constexpr int marker_murky = 104;
    /// The surface is this far above the marker (DOS Y - 0x10).
    static constexpr float marker_lift = 0x10;
    /// The glide, units per second: [0x38910] 0x1000 / 0x800 in 24.8.
    static constexpr float glide_clear = 16.0f;
    static constexpr float glide_murky = 8.0f;

    WaterLevel(int marker, float surface)
        : marker_(marker), surface_(surface), target_(surface) {}

    /// 103 or 104.
    int marker() const { return marker_; }
    /// The surface now (world Y).
    float surface() const { return surface_; }
    /// Where the surface glides to (world Y).
    float target() const { return target_; }
    float glide() const {
        return marker_ == marker_clear ? glide_clear : glide_murky;
    }
    /// The HAZE file the post-process remaps through.
    const char* haze_file() const {
        return marker_ == marker_clear ? "HAZE.005" : "HAZE.006";
    }
    int haze_row() const { return marker_ == marker_clear ? 8 : 3; }

    /// The map's water: its first marker 103 (else 104), or nullopt for a dry
    /// map.
    static std::optional<WaterLevel> find(const formats::MapFile& map);

    /// A water act: `absolute` sends the target to `value` (world Y), else
    /// moves it by `value` (up positive).
    void move(float value, bool absolute) {
        target_ = absolute ? value : target_ + value;
    }

    /// Puts the surface and its target at `surface` (a saved state).
    void set(float surface, float target) {
        surface_ = surface;
        target_ = target;
    }

    /// One frame of the glide (FUN_00121083): at most glide() x dt towards the
    /// target.
    void tick(float dt);

private:
    int marker_ = marker_clear;
    float surface_ = 0.0f;
    float target_ = 0.0f;
};

}  // namespace skynet::water
