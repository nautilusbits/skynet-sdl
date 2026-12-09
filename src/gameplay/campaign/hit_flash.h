#pragma once

// Port of SkyNet.Game/Campaign/HitFlash.cs: the red flash of a hit the
// soldier lives through (SKYNET.EXE v1.01). The hit sets bit 1 of [0x5f17a]
// (FUN_00122b52), and every frame FUN_0013d6e3 remaps the 3D view through row
// round(level) of SHADE.003, then adds 40 rows a second to the level. Past row
// 7 the flash ends and the level goes back to 4, so a map's first flash runs
// rows 0-7 (175 ms) and every later one rows 4-7 (75 ms). Row 0 turns every
// colour red, row 7 leaves the view almost as drawn.
//
//   level  0 -1-2-3- 4 -5-6- 7 | end -> level 4
//   row    all red  ...  faint | (map entry: level 0)

#include <cstdint>
#include <optional>
#include <vector>

namespace skynet::formats {
class GameData;
}

namespace skynet::campaign {

class HitFlash {
public:
    /// SkyNET's flash table: `rows` rows of 256 palette indices.
    static constexpr const char* table_file = "SHADE.003";
    static constexpr int rows = 8;

    /// SHADE.003, rows x 256 bytes; Future Shock ships none and SKYNET.EXE
    /// reads SkyNET's, so SkyNET's copy there. Nullopt when absent or not that
    /// size.
    static std::optional<std::vector<std::uint8_t>> load_table(
        const formats::GameData& data);

    /// A flash runs.
    bool active() const noexcept { return active_; }

    /// The SHADE.003 row the view goes through now; nullopt: no flash.
    std::optional<int> row() const;

    /// How red the view is, 1 (row 0, all red) to 0 (row 7, as drawn): the
    /// enhanced look's overlay.
    float strength() const;

    /// A hit the soldier lived through; a running flash runs on.
    void start() noexcept { active_ = true; }

    /// The frame's step, after its row was drawn.
    void tick(float seconds);

    /// Map entry (FUN_0013d600): no flash, the next starts at row 0.
    void reset() noexcept;

private:
    float level_ = 0.0f;
    bool active_ = false;
};

}  // namespace skynet::campaign
