#pragma once

// Port of SkyNet.Game/Vehicles/MapBorder.cs: the map's own fence (DOS
// FUN_00122711 builds the boxes, FUN_00122789 checks every commit of the
// player's move; the Godot port's LevelLoader.border_boxes and
// fly_camera._border_clamp). PAIRS of markers of one type 30-39, in record
// order, span boxes in x/z; every move of the player - on foot, in the jeep or
// in the HK - has to end inside one of them, or it is UNDONE and the speed
// zeroed. That is MAP.260's invisible wall, which keeps the jeep in the town
// and on the inner highway lane. A map without such markers has no fence.
//
// Within hint_margin of an edge or of the map's extent, standing in one box
// only (or on an unfenced map), the engine prints hint slot 8 ([G9]; on
// MAP.260 "The highway is the other way.") once, re-armed when the player
// leaves the band.
//
// The Godot port's refuge rule: when the position before the move is outside
// every box too (a spawn, a loaded save, a stuck reset put the player there),
// the move stands - restoring it would freeze him for good - and the fence
// holds from the moment he is inside a box.

#include <optional>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::formats {
class MapFile;
}
namespace skynet::player {
class PlayerController;
}

namespace skynet::vehicles {

/// One fence box in world x/z (x, -z of the records), min/max corners.
struct BorderBox {
    retroeng::Vec2 min;
    retroeng::Vec2 max;
};

class MapBorder {
public:
    /// The hint band along an edge (world units).
    static constexpr float hint_margin = 64.0f;
    /// The hint slot the edge prints ([G9]).
    static constexpr int hint_slot = 8;
    static constexpr int first_type = 30;
    static constexpr int last_type = 39;

    /// The map's extent inside its grid (FUN_001369d5): DOS x and z from
    /// this far in.
    static constexpr int extent_inset = 0x100;

    /// `extent`: the map's in world x/z; none (a test's fence) has no edge.
    explicit MapBorder(std::vector<BorderBox> boxes,
                       std::optional<BorderBox> extent = std::nullopt);

    static const MapBorder& none();

    /// The fence of `map`: for each type 30..39, its markers paired in record
    /// order (an odd one left over spans nothing).
    static MapBorder from(const formats::MapFile& map);

    /// The boxes in world x/z (x, -z of the records), min/max corners.
    const std::vector<BorderBox>& boxes() const noexcept { return boxes_; }
    bool fenced() const noexcept { return !boxes_.empty(); }

    /// Is the x/z point inside one of the boxes (min inclusive, max exclusive,
    /// as Godot's Rect2)?
    bool inside(const retroeng::Vec3& p) const;
    /// The index of the box holding the point, -1 when none.
    int box_at(const retroeng::Vec3& p) const;

    /// After a move from `before`: puts the body back and stops it when the
    /// move left the fence (true; the caller zeroes a vehicle's own speed
    /// too). `hint`: the edge band was just entered, print the hint.
    bool clamp(player::PlayerController& body, const retroeng::Vec3& before,
               bool& hint);

private:
    /// FUN_00122789's band: inside one box at most (none on an unfenced map)
    /// and within hint_margin of an edge, the hint prints once; elsewhere it
    /// re-arms. True: print.
    bool band(float edge, int boxes);

    /// How far in from the map's extent `p` stands (+inf with no extent);
    /// none outside it.
    std::optional<float> extent_edge(const retroeng::Vec3& p) const;

    int box_count(const retroeng::Vec3& p) const;

    std::vector<BorderBox> boxes_;
    // World x/z; nullopt: no extent (a test's fence).
    std::optional<BorderBox> extent_;
    bool hinted_ = false;
};

}  // namespace skynet::vehicles
