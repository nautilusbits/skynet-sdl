#pragma once

// Port of SkyNet.Game/Behaviour/ActRules.cs: the SkyNET act rules as data, one
// row per act id (docs/game-logic/action-handlers.md; the Godot port's
// rules_skynet.gd, whose rows this follows). Shared by the runtime and the
// tests.

#include <optional>
#include <unordered_map>

namespace skynet::behaviour {

/// What an act id makes of the entity that carries it (one handler family of
/// the table at SKYNET.EXE 0x59e00).
enum class ActKind {
    None,
    Light,
    Destructible,
    Demolish,
    Hint,
    Objective,
    Fail,
    Relay,
    Mover,
    Water,
    SoundCue,
    SoundLoop,
    Voice,
    ProxGate,
    Exit,
    ProxChain,
    Spawn,
    Pickup,
    Inert,
    Undecoded,
};

/// When a handler runs: in the tick bit 0 goes up, or every tick it is up.
enum class FireEdge { Edge, Level };

/// What a handler does to its own record after it ran.
enum class OnFire { Clear, Retire, Swap, Force1, None };

/// The mover families of the handler table.
enum class MoverFamily { Slide, Swing, Jump, Slide5F, Rot };

/// One row of the table: the act's kind, the slot's two config words and how
/// it fires.
struct ActRule {
    ActKind kind = ActKind::None;
    int p4 = 0;
    int p6 = 0;
    FireEdge fire = FireEdge::Edge;
    OnFire on_fire = OnFire::Clear;
    MoverFamily family = MoverFamily::Slide;

    bool operator==(const ActRule& o) const {
        return kind == o.kind && p4 == o.p4 && p6 == o.p6 && fire == o.fire &&
               on_fire == o.on_fire && family == o.family;
    }
};

/// A mover act worked out: family, DOS axis (0 X, 1 Y, 2 Z), span of the
/// travel, direction sign, speed (0 = instant).
struct MoverParams {
    MoverFamily family = MoverFamily::Slide;
    int axis = 0;
    int p4 = 0;
    float span = 0.0f;
    float sign = 1.0f;
    float speed = 0.0f;

    /// A continuous rotator (0x39-0x3E): turns while its bit is up, never
    /// arrives.
    bool spins() const { return family == MoverFamily::Rot && speed > 0.0f; }
};

/// A water mover: (DOS delta, the act this one turns into; 0 none).
struct WaterAct {
    int delta = 0;
    int partner = 0;

    bool operator==(const WaterAct& o) const {
        return delta == o.delta && partner == o.partner;
    }
};

/// A mover id's row of the 0x59e00 slot config words.
struct MoverSlot {
    MoverFamily family = MoverFamily::Slide;
    int p4 = 0;
    int p6 = 0;
};

class ActRules {
public:
    static constexpr int light_toggle = 0x01, light_flicker = 0x02,
                         light_strobe = 0x03;
    static constexpr int light_fade_up_first = 0x0D,
                         light_fade_down_last = 0x12;
    static constexpr int destruct_ramp = 0x18, destruct_stage = 0x19;
    static constexpr int demolish = 0x1B;
    static constexpr int hint_first = 0x1C, hint_last = 0x25;
    static constexpr int objective_first = 0x26, objective_last = 0x2A;
    static constexpr int fail = 0x2B;
    static constexpr int relay = 0x2C, relay_at = 1;
    static constexpr int voice = 0xED, sound_loop = 0xEE;
    static constexpr int prox_gate = 0xEF, exit_act = 0xF0, prox_chain_a = 0xF1,
                         prox_chain_b = 0xF2;
    static constexpr int spawn = 0xF3, pickup = 0xFD, unknown_1a = 0x1A,
                         spent_first = 0xFE;
    /// State bit 0x10: a walk-on pad (the floor polygon's owner record).
    static constexpr int pad_bit = 0x10;
    /// State bit 0x08 on a named variant-1 trigger: a wall button, answered by
    /// the crosshair.
    static constexpr int wall_button_bit = 0x08;
    /// State bit 0x02: every hit walks the chain (ObjHit v1.01 0x139819), hit
    /// points or not.
    static constexpr int hit_flip_bit = 0x02;

    static constexpr float swing_speed = 512.0f;
    static constexpr float slide_speed_slow = 70.0f, slide_speed_fast = 140.0f;
    /// Continuous rotators 0x39-0x3E: 0x200 angle units a second, a quarter
    /// turn (v1.01 0x138544).
    static constexpr float rot_speed = 512.0f;
    /// 0x5F free fall (v1.01 0x1385a0): v^2 = 0x3100 * s in 1/16 units, i.e.
    /// g = 392 u/s^2.
    static constexpr float fall_gravity = 392.0f;
    /// 0x5F's least fallen distance for the speed (8 sixteenths, 0x1385b8).
    static constexpr float fall_start = 0.5f;

    /// 0xEF: 60 units from the eye (v1.01 0x1386c0).
    static constexpr float prox_gate_radius = 60.0f;
    static constexpr float prox_chain_a_radius = 256.0f,
                           prox_chain_b_radius = 1024.0f;
    /// The port's touch radius of an 0xF0 doorway sprite (2D, feet) and its
    /// vertical window: one storey (128 u), so a doorway does not reach the
    /// floors under it (Future Shock MAP.013's exit @03d84 hangs 42 u over its
    /// own floor, 170 and 293 u over the two below).
    static constexpr float teleport_touch_radius = 90.0f,
                           prox_vertical_window = 128.0f;
    /// How far a network client's crosshair reaches a wall button (Godot
    /// USE_RAY).
    static constexpr float use_ray = 600.0f;
    /// One TRANSFRM.PRS stage per qualifying hit or enable: the counter step
    /// of handler 0x120833.
    static constexpr float destruct_per_stage = 16.0f;
    /// Flicker/strobe lights step once a DOS frame (0x137f13, 0x137f3b), at
    /// the robots' DOS frame rate (Robots::dos_fps); a flicker toggles when
    /// rand & 0x1f is over 15.
    static constexpr float light_fx_tick = 1.0f / 35.0f;
    static constexpr int flicker_roll = 0x20, flicker_over = 15;
    /// Path vehicles (cargo truck, convoy): enemy types 46-52 driving a marker
    /// chain.
    static constexpr int path_vehicle_first = 46, path_vehicle_last = 52;

    /// Mover ids -> (family, p4, p6) from the 0x59e00 slot config words.
    static const std::unordered_map<int, MoverSlot>& mover_table();

    /// One-shot sound cues 0xDB-0xEB -> the sound id (slot +4 word).
    static const std::unordered_map<int, int>& sound_one_shot();

    /// Water movers 0xD6-0xDA -> (DOS delta, the act this one turns into).
    /// Delta 0: the level goes to the entity's own Y; a negative DOS delta
    /// raises the surface.
    static const std::unordered_map<int, WaterAct>& water_acts();

    /// The row of an act id; an undecoded row when the table has none.
    static const ActRule& rule(int act);

    /// The row as a particular record carries it: a light act means a light
    /// only on a variant-2 record (the handlers write that record's intensity
    /// and enable words).
    static ActRule rule(int act, int variant);

    static bool is_mover(int act);
    static bool is_destructible(int act);
    static bool is_prox_chain(int act);
    static bool is_trigger(int act);

    /// What a mover act comes to (rules_skynet.gd mover_params); nullopt when
    /// the act is not a mover (C# throws).
    static std::optional<MoverParams> mover(int act);

    /// The light op name of a light act (the graph's vocabulary).
    static const char* light_op(int act);
};

}  // namespace skynet::behaviour
