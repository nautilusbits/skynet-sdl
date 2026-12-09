#pragma once

// Port of SkyNet.Game/NightMoon.cs: the night moon's joke (SKYNET.EXE v1.01):
// shoot it and it says "OW!"; after enough hits it falls out of the sky.
// <code>
//   FUN_0013a132 (night maps, [0x54c96] == 1): draws TEXTURE.359 record 2 at
//       the projection of (0x64000, -0x3e800 + [0x5bd14], 0x32000) and keeps
//       its screen centre in [0x5bd04/08]
//   FUN_001261b1 (the trigger: the gun, the jeep/HK gun; not the thrown items,
//       FUN_001263cc) nothing under the crosshair ([0x44604] == 1,
//       FUN_00125bef) and the crosshair (the projection centre) within 15 px of
//       that centre on both axes -> FUN_0012f8f7("OW!" at 0x44608, colour 8),
//       [0x5bd18] += 1; >= 25 -> [0x5bd10] = 0x18800
//   FUN_0013a210 (every frame, dt = [0x43200] in 16.16 s):
//       [0x5bd0c] += (accel / 2)*dt, [0x5bd14] += [0x5bd0c]*dt;
//       past 0x7d000 -> accel, speed and hits 0 (the drop stays: the moon lies
//       below the horizon)
//   FUN_0013a1e7 (every map load, FUN_00121bdf): all of it 0
// </code>
// No sound, nothing saved (a load enters the map afresh), nothing sent over
// the network.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "retroeng/core/math.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet {

/// Whether a map has the moon (NightMoon::sky_of).
enum class MoonSky { None, Shown };

class NightMoon final {
public:
    /// The moon's rest vector before the camera's rotation (DOS x, y down, z).
    static constexpr int rest_x = 0x64000;
    static constexpr int rest_y = -0x3e800;
    static constexpr int rest_z = 0x32000;
    /// The fall's acceleration the 25th hit sets ([0x5bd10], 16.16 DOS units a
    /// second^2; halved as used).
    static constexpr int fall_acceleration = 0x18800;
    /// The hit that starts the fall (cmp [0x5bd18], 0x19).
    static constexpr int hits_to_fall = 25;
    /// The drop at which the fall ends (FUN_0013a210: cmp 0x7d000): the moon
    /// mirrored below the horizon.
    static constexpr int landed = 0x7d000;
    /// The crosshair's reach round the moon's centre, DOS screen pixels on
    /// each axis.
    static constexpr int hit_pixels = 15;
    /// DOS's 320 x 200 projection (x 200, y 180 pixels per unit of x/z, y/z).
    static constexpr float focal_x = 200.0f;
    static constexpr float focal_y = 180.0f;
    /// The line (string at 0x44608) and its colour (FUN_0012f8f7's DL).
    static constexpr const char* text = "OW!";
    static constexpr std::uint8_t colour = 8;

    /// The map draws the moon: a night outdoor map (not the dusk ones, not
    /// indoors).
    bool shown() const { return shown_; }
    /// Hits since the map's load or the last landing ([0x5bd18]).
    int hits() const { return hits_; }
    /// The fall's acceleration ([0x5bd10]), its speed ([0x5bd0c]) and the drop
    /// so far ([0x5bd14]), DOS 16.16 units.
    int acceleration() const { return acceleration_; }
    int speed() const { return speed_; }
    int drop() const { return drop_; }
    bool falling() const { return acceleration_ != 0 || speed_ != 0; }
    /// The fall ran its course on this map (the moon lies below the horizon).
    bool down() const { return drop_ > landed; }

    /// A shot on the moon: the line to show (text, colour).
    std::function<void(const std::string&, std::uint8_t)> said;

    /// A map's load (FUN_0013a1e7): no hits, no fall.
    void reset(MoonSky sky);

    /// The moon shows on the night outdoor maps: not the dusk ones
    /// (DuskMaps::contains), not indoors.
    static MoonSky sky_of(int map, const formats::MapFile& file);

    /// One frame's fall (FUN_0013a210, the DOS 16.16 fixed-point steps).
    void tick(float dt);

    /// The moon's vector now in DOS axes (y down).
    retroeng::Vec3 dos_vector() const;

    /// The way to the moon now, world axes: DOS (x, y, z) -> (x, -y, -z).
    retroeng::Vec3 direction() const;

    /// The moon's centre from the crosshair in DOS screen pixels (x right, y
    /// up) for a view along `forward`; null when it is behind the eye (DOS does
    /// not draw it).
    std::optional<retroeng::Vec2> offset(const retroeng::Vec3& forward,
                                         const retroeng::Vec3& right,
                                         const retroeng::Vec3& up) const;

    /// The crosshair is within hit_pixels of the moon's centre on both axes.
    bool on_crosshair(const retroeng::Vec3& forward,
                      const retroeng::Vec3& right,
                      const retroeng::Vec3& up) const;

    /// A trigger pull with nothing under the crosshair: a hit when the moon is
    /// on it.
    bool shoot(const retroeng::Vec3& forward, const retroeng::Vec3& right,
               const retroeng::Vec3& up);

    /// One hit: "OW!", the count, and from the 25th the fall (the console's
    /// `moon hit`).
    void hit();

    /// Starts the fall now, as the 25th hit does (the console's `moon fall`).
    void fall();

    /// The state for the console.
    std::string describe() const;

private:
    static int mul(int a, int b);

    bool shown_ = false;
    int hits_ = 0;
    int acceleration_ = 0;
    int speed_ = 0;
    int drop_ = 0;
};

}  // namespace skynet
