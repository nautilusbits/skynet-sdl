#pragma once

// Port of SkyNet.Game/Behaviour/BehaviourModel.cs: classification of the MAP
// records, shared by the runtime, the level's draw split and the collision
// split. Pure functions of the records and TRANSFRM.PRS.

#include <set>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/transfrm_prs.h"

namespace skynet::behaviour {

/// Which behaviour node an entity becomes (the Godot port's
/// level_behaviour.gd kind_of).
enum class NodeKind {
    /// Static geometry, a plain sprite or a placement marker.
    None,
    Mover,
    Destructible,
    Damageable,
    Trigger,
    Exit,
    SoundLoop,
    Voice,
    SoundCue,
    Message,
    Objective,
    /// Lights, water, relays, spawns, and relays a chain passes through.
    Raw,
};

class BehaviourModel {
public:
    /// The TRANSFRM.PRS of the data (in MDMDBRIF.BSA); empty when it is
    /// missing.
    static formats::TransfrmPrs load_transfrm(const formats::GameData& data);

    /// The level-axes position of a record (DOS (x, y, z) -> (x, -y, -z)).
    static retroeng::Vec3 position(const formats::MapEntity& e);

    /// A variant-1 record's placement (Level.Rotation then the translation),
    /// from 11-bit Euler units that may be fractional (a swinging door).
    static retroeng::Mat4 placement(const retroeng::Vec3& euler,
                                    const retroeng::Vec3& position);

    /// (pitch, yaw, roll) in 11-bit units.
    static retroeng::Vec3 euler(const formats::MapEntity& e);

    /// The entity a record's chain link points at (nullptr: end, self loop,
    /// garbage).
    static const formats::MapEntity* link_of(const formats::MapFile& map,
                                             const formats::MapEntity& e);

    /// Every offset another (non-marker) record's chain points at.
    static std::set<int> chain_targets(const formats::MapFile& map);

    static bool has_stages(const formats::MapFile& map,
                           const formats::MapEntity& e,
                           const formats::TransfrmPrs& transfrm);

    /// The node kind of a record.
    static NodeKind kind_of(const formats::MapFile& map,
                            const formats::MapEntity& e,
                            const formats::TransfrmPrs& transfrm,
                            const std::set<int>& targeted);

    /// Does this variant-1 mesh move, change stage or disappear in play, so
    /// that it cannot live in the merged static mesh and the static collision
    /// grid? Movers, TRANSFRM.PRS wrecks, demolished records and everything
    /// with hit points or hit/death bits.
    static bool is_dynamic(const formats::MapFile& map,
                           const formats::MapEntity& e,
                           const formats::TransfrmPrs& transfrm);

    /// A wall switch: a variant-1 0xEF gate with state bit 3. The gate handler
    /// (v1.01 0x13868d) ends, after its ObjFlipLink, with
    /// `if (sub+0x12 & 8) sub+4 = (sub+4 + 0x400) & 0x7FF` (0x13873e): every
    /// press turns the record's yaw half round. The switch models
    /// (BUTTON01-04, 232BUTTO, 232KYPD1, BTNA ...) are one quad with the OFF
    /// art on the front face and the ON art on the back, so the turn is what
    /// lights the white panel, presses the purple one in and flips the lever;
    /// the next press turns it back.
    static bool is_switch(const formats::MapEntity& e);

    /// The 11-bit yaw a switch's press adds (0x400 = 180 degrees).
    static constexpr int switch_turn = 0x400;

    /// The model names a dynamic entity shows, by stage: its own mesh, or its
    /// TRANSFRM.PRS frames.
    static std::vector<std::string> stage_meshes(
        const formats::MapFile& map, const formats::MapEntity& e,
        const formats::TransfrmPrs& transfrm);
};

}  // namespace skynet::behaviour
