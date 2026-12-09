#pragma once

// Port of SkyNet.Formats/AisData.cs: SkyNET's enemy AI data, kept in the
// executable (SKYNET.EXE; it is not a data file): the enemy type table, each
// type's AIS script as decoded ops, the animation blocks the scripts start, and
// the ammo table. Ported there from the Godot port's generator; the VM is not
// run here. v1.01 tables sit 0x100 above v1.00's and the op handlers 0x500
// higher.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "formats/bytes.h"
#include "formats/le_executable.h"

namespace skynet::formats {

/// The kinds of 16-byte AIS op {fn, a, b, c}, named by their handler in the
/// VM (FUN_0012a500 in v1.00).
enum class AisOpKind {
    /// A handler this reader does not know, or not a pointer: the walk stops
    /// here (the Godot port's "end").
    End,
    /// if pred(a) cmp b goto c, else fall through. Runs on in the same tick.
    If,
    /// goto a. Runs on in the same tick.
    Goto,
    /// Wait a/70 s; c != 0 freezes the animation. Ends the tick.
    Wait,
    /// Start the animation block at a. Ends the tick.
    Anim,
    /// Play sound a. Runs on in the same tick.
    Sound,
    /// var[a] = b (a is a byte offset into the actor's parameter block). Ends
    /// the tick.
    Set,
    /// var[a] = pred(b). Ends the tick.
    SetFn,
    /// var[a] += b. Ends the tick.
    Add,
};

/// The comparison of an If (one handler each).
enum class AisCompare { None, Le, Lt, Gt, Eq0, Ne0 };

/// The predicates an IF or SETFN reads (handlers 0x12a6b8.. in v1.00).
enum class AisPredicate {
    Unknown,
    /// 1 when the player is NOT perceived.
    See,
    Distance,
    /// Bearing to the player, 0..2047.
    Bearing,
    BearingAbs,
    /// Random 0..1023.
    Random,
    AngleToPlayer,
    /// Animation flags & arg.
    AnimFlags,
    /// Actor flags & arg (0x1000 = movement blocked).
    Flags,
};

/// One decoded AIS op. a, b, c are the raw operands; for If the predicate comes
/// from a, for SetFn from b. target is the jump VA (If/Goto) and anim_va the
/// animation block (Anim), both corrected by +0x30000. The next op is
/// va + 16.
struct AisOp {
    std::uint32_t va = 0;
    AisOpKind kind = AisOpKind::End;
    std::uint32_t handler = 0;
    int a = 0;
    int b = 0;
    int c = 0;
    AisPredicate predicate = AisPredicate::Unknown;
    std::uint32_t predicate_handler = 0;
    AisCompare compare = AisCompare::None;
    std::uint32_t target = 0;
    std::uint32_t anim_va = 0;

    std::uint32_t next() const { return va + 16; }

    bool operator==(const AisOp& other) const {
        return va == other.va && kind == other.kind &&
               handler == other.handler && a == other.a && b == other.b &&
               c == other.c && predicate == other.predicate &&
               predicate_handler == other.predicate_handler &&
               compare == other.compare && target == other.target &&
               anim_va == other.anim_va;
    }
};

/// One entry of an animation block: a model frame and its flags (bit 0 = last).
struct AisAnimFrame {
    std::uint16_t frame = 0;
    std::uint16_t flags = 0;

    bool operator==(const AisAnimFrame& other) const {
        return frame == other.frame && flags == other.flags;
    }
};

/// An animation block {u32 type, u32 n, u32 fps, u16 flags, (u16 frame, u16
/// frame_flags)...}; the list ends at the entry with frame_flags & 1 (n is not
/// trusted). Type 1 is an animation; fps() is 0 for other types.
struct AisAnimBlock {
    static constexpr std::uint16_t one_shot = 4;
    static constexpr std::uint16_t loop = 8;
    static constexpr std::uint16_t firing_pose = 0x100;

    std::uint32_t va = 0;
    std::uint32_t type = 0;
    std::uint32_t count = 0;
    std::uint32_t raw_fps = 0;
    std::uint16_t flags = 0;
    std::vector<AisAnimFrame> frames;

    int fps() const {
        return type == 1 ? static_cast<int>(raw_fps) : 0;
    }

    bool operator==(const AisAnimBlock& other) const {
        return va == other.va && type == other.type && count == other.count &&
               raw_fps == other.raw_fps && flags == other.flags &&
               frames == other.frames;
    }
};

/// Fire parameters (from the 36-dword block, family-dependent indices): muzzle
/// offset, ammo type, bolt speed (negative = alternate muzzle X, twin barrels),
/// rate, range and the aim gate (an 11-bit bearing for walkers/turrets,
/// cos*65536 for hovers and flyers).
struct AisFire {
    int muzzle_x = 0;
    int muzzle_y = 0;
    int muzzle_z = 0;
    int ammo = 0;
    int speed = 0;
    int rate = 0;
    int range = 0;
    int aim_gate = 0;

    bool operator==(const AisFire& other) const {
        return muzzle_x == other.muzzle_x && muzzle_y == other.muzzle_y &&
               muzzle_z == other.muzzle_z && ammo == other.ammo &&
               speed == other.speed && rate == other.rate &&
               range == other.range && aim_gate == other.aim_gate;
    }
};

/// A child segment {continue, child_type, ox, oy, oz, pitch, yaw, roll} (32
/// bytes); the entry with continue = 0 is the last.
struct EnemySegment {
    int child_type = 0;
    int x = 0;
    int y = 0;
    int z = 0;
    int pitch = 0;
    int yaw = 0;
    int roll = 0;

    bool operator==(const EnemySegment& other) const {
        return child_type == other.child_type && x == other.x &&
               y == other.y && z == other.z && pitch == other.pitch &&
               yaw == other.yaw && roll == other.roll;
    }
};

/// A death part: debris type and offset (kind 0 = one part at the origin).
struct EnemyDeathPart {
    int type = 0;
    int x = 0;
    int y = 0;
    int z = 0;

    bool operator==(const EnemyDeathPart& other) const {
        return type == other.type && x == other.x && y == other.y &&
               z == other.z;
    }
};

/// Frame event of a walker or head: on `frame` play `sound`.
struct AisFrameEvent {
    int frame = 0;
    int sound = 0;

    bool operator==(const AisFrameEvent& other) const {
        return frame == other.frame && sound == other.sound;
    }
};

/// One record of the enemy type table (100 x 0x1C bytes) with its parameter
/// block read through the layout of its AI state. Fields the state's layout
/// lacks are null.
struct EnemyType {
    int index = 0;
    /// The seven raw dwords of the table record.
    std::vector<std::uint32_t> record;
    /// The .3D name in MDMDENMS.BSA, lower case without ".3d"; "" when none.
    std::string name;
    std::string model_file;
    /// A mod robot's own look: the name its ENHANCED replacement
    /// (models/LOOK.glb) is found under instead of model_file's; "" for DOS's
    /// types.
    std::string look;
    /// AI state id (+0x08): 2 turret, 6 hover, 7 walker, 8 head, 9 flyer,
    /// 10 machine, 11 path vehicle, 12 dormant trap, 13 tank...
    int state = 0;
    /// The 36-dword parameter block (+0x14), zeros when the record has none.
    std::vector<int> params;
    /// dw0 clamped to 0..0x7FFF.
    int hit_points = 0;
    std::optional<int> speed;
    std::optional<int> near;
    std::optional<int> turn;
    std::optional<int> axis;
    std::optional<int> angle_min;
    std::optional<int> angle_max;
    std::optional<int> range;
    std::optional<int> altitude;
    std::optional<int> vertical_accel;
    std::optional<int> avoid_radius;
    std::optional<int> forward_speed;
    /// A hover's shape (dw5 -> {x, y, z, r}): |y|, how far above the
    /// soldier's trail it flies (0x1375e6).
    std::optional<int> shape_height;
    /// Null when the layout has no fire fields or rate or range is not
    /// positive (the type never shoots).
    std::optional<AisFire> fire;
    /// First op of the AIS script (VA), when the layout has a script that
    /// points into the image.
    std::optional<std::uint32_t> script_va;
    std::vector<AisFrameEvent> events;
    /// Engine loop sound, when the layout's engine block has type 5.
    std::optional<int> engine_sound;
    std::vector<EnemyDeathPart> death;
    /// The kind word of the death spec (+0x10) when it points at one.
    std::optional<int> death_kind;
    std::vector<EnemySegment> segments;

    bool operator==(const EnemyType& other) const {
        return index == other.index && record == other.record &&
               name == other.name && model_file == other.model_file &&
               look == other.look && state == other.state &&
               params == other.params && hit_points == other.hit_points &&
               speed == other.speed && near == other.near &&
               turn == other.turn && axis == other.axis &&
               angle_min == other.angle_min && angle_max == other.angle_max &&
               range == other.range && altitude == other.altitude &&
               vertical_accel == other.vertical_accel &&
               avoid_radius == other.avoid_radius &&
               forward_speed == other.forward_speed &&
               shape_height == other.shape_height && fire == other.fire &&
               script_va == other.script_va && events == other.events &&
               engine_sound == other.engine_sound && death == other.death &&
               death_kind == other.death_kind && segments == other.segments;
    }
};

/// One ammo-type record (stride 0x32): family 0 hitscan, 1 gravity, 2 straight
/// bolt.
struct AmmoType {
    int index = 0;
    std::uint32_t callback = 0;
    int family = 0;
    std::string model;
    int impact_bank = 0;
    int damage = 0;
    int blast_radius = 0;
    int life_ticks = 0;
    int fire_sound = 0;
    int impact_sound = 0;

    bool operator==(const AmmoType& other) const {
        return index == other.index && callback == other.callback &&
               family == other.family && model == other.model &&
               impact_bank == other.impact_bank && damage == other.damage &&
               blast_radius == other.blast_radius &&
               life_ticks == other.life_ticks &&
               fire_sound == other.fire_sound &&
               impact_sound == other.impact_sound;
    }
};

class AisData {
public:
    /// Where a build keeps its tables.
    struct Build {
        std::string version;
        std::uint32_t enemy_table = 0;
        std::uint32_t ammo_table = 0;
        std::uint32_t code_shift = 0;

        bool operator==(const Build& other) const {
            return version == other.version &&
                   enemy_table == other.enemy_table &&
                   ammo_table == other.ammo_table &&
                   code_shift == other.code_shift;
        }
    };

    static const Build& v100();
    static const Build& v101();

    /// Stored data pointers are object-relative; add this for the VA.
    static constexpr std::uint32_t pointer_base = 0x30000;
    static constexpr int param_count = 36;
    static constexpr int record_size = 0x1C;
    static constexpr int ammo_stride = 0x32;
    static constexpr int ammo_count = 25;
    /// Dormant robots (state 12, marker sub+2 != 0): the teleport-in effect
    /// bank and sound.
    static constexpr int trap_effect_bank = 367;
    static constexpr int trap_sound = 0x26;

    /// Parse SKYNET.EXE (v1.01, or v1.00); nullopt when it is not a SkyNet LE
    /// image with an enemy table.
    static std::optional<AisData> parse(ByteSpan exe_bytes);

    /// The data as already decoded (the shipped tables).
    AisData(const Build& build, std::vector<EnemyType> types,
            std::vector<AmmoType> ammo, std::vector<AisOp> ops,
            std::vector<AisAnimBlock> anims);

    const Build& tables() const { return tables_; }
    const std::vector<EnemyType>& types() const { return types_; }
    const std::vector<AmmoType>& ammo() const { return ammo_; }
    /// Every op reachable from a type's script, by VA.
    const std::map<std::uint32_t, AisOp>& ops() const { return ops_; }
    /// Every animation block an ANIM op starts, by VA.
    const std::map<std::uint32_t, AisAnimBlock>& anims() const {
        return anims_;
    }

    /// The ops of a script in a fixed order (breadth first from `start`; an
    /// IF's fall-through before its target), so two builds whose scripts sit at
    /// different VAs compare equal.
    std::vector<AisOp> script_ops(std::uint32_t start) const;

private:
    AisData(const LeExecutable& exe, const Build& build);

    void read_types();
    EnemyType read_type(int index, const std::array<std::uint32_t, 7>& rec);
    void read_ammo();
    void decode_script(std::uint32_t start);
    void decode_anim(std::uint32_t va);
    AisPredicate predicate(int raw) const;

    std::optional<LeExecutable> exe_;
    Build tables_;
    std::vector<EnemyType> types_;
    std::vector<AmmoType> ammo_;
    std::map<std::uint32_t, AisOp> ops_;
    std::map<std::uint32_t, AisAnimBlock> anims_;
};

}  // namespace skynet::formats
