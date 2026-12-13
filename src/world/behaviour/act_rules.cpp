#include "world/behaviour/act_rules.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace skynet::behaviour {
namespace {

const ActRule& undecoded_rule() {
    static const ActRule rule{ActKind::Undecoded, 0, 0, FireEdge::Edge,
                              OnFire::None};
    return rule;
}

const ActRule& not_a_light() {
    static const ActRule rule{ActKind::Inert, 0, 0, FireEdge::Edge,
                              OnFire::None};
    return rule;
}

std::unordered_map<int, MoverSlot> build_movers() {
    std::unordered_map<int, MoverSlot> m;
    auto pairs = [&m](int first, MoverFamily family, int p4,
                      std::initializer_list<int> p6s) {
        int i = 0;
        for (int p6 : p6s) {
            m[first + i] = MoverSlot{family, p4, p6};
            ++i;
        }
    };

    pairs(0x30, MoverFamily::Jump, 0, {512, 65024});
    pairs(0x32, MoverFamily::Jump, 1, {512, 65024});
    pairs(0x34, MoverFamily::Jump, 2, {512, 65024});
    pairs(0x36, MoverFamily::Rot, 0, {1024});
    pairs(0x37, MoverFamily::Rot, 1, {1024});
    pairs(0x38, MoverFamily::Rot, 2, {1024});
    pairs(0x39, MoverFamily::Rot, 0, {0, 0});
    pairs(0x3b, MoverFamily::Rot, 1, {0, 0});
    pairs(0x3d, MoverFamily::Rot, 2, {0, 0});
    pairs(0x3f, MoverFamily::Slide, 0, {64, 64, 128, 128, 256, 256, 512, 512});
    pairs(0x59, MoverFamily::Slide, 1, {64, 64, 128, 128, 256, 256});
    m[0x5f] = MoverSlot{MoverFamily::Slide5F, 316, 128};
    pairs(0x61, MoverFamily::Slide, 1,
          {512, 512, 2048, 2048, 2560, 2560, 24, 24, 768, 768, 480, 480, 378,
           378, 1024, 1024, 1520, 1520});
    pairs(0x73, MoverFamily::Slide, 2,
          {64, 64, 128, 128, 256, 256, 512, 512, 640, 640, 384, 384});
    pairs(0x8d, MoverFamily::Swing, 0, {256, 256, 512, 512, 1024, 1024});
    // 0xA5/0xA6 belong to the slide handler: the lift (MAP.233's elevator, 688
    // units up).
    pairs(0xa5, MoverFamily::Slide, 1, {688, 688});
    pairs(0xa7, MoverFamily::Swing, 1, {256, 256, 512, 512, 1024, 1024});
    // Zero slides: the limit word is 0, so they flip parity, clear their bit
    // and never move.
    pairs(0xbd, MoverFamily::Slide, 0, {0, 0, 0, 0});
    pairs(0xc1, MoverFamily::Swing, 2, {256, 256, 512, 512, 1024, 1024});
    return m;
}

const std::unordered_map<int, MoverSlot>& movers() {
    static const std::unordered_map<int, MoverSlot> table = build_movers();
    return table;
}

std::unordered_map<int, ActRule> build_rules() {
    std::unordered_map<int, ActRule> r;

    r[0x00] = ActRule{ActKind::None, 0, 0, FireEdge::Edge, OnFire::None};
    r[ActRules::light_toggle] = ActRule{ActKind::Light};
    r[ActRules::light_flicker] = ActRule{ActKind::Light, 0, 0,
                                         FireEdge::Level, OnFire::None};
    r[ActRules::light_strobe] = ActRule{ActKind::Light, 0, 0, FireEdge::Level,
                                        OnFire::None};
    r[ActRules::demolish] = ActRule{ActKind::Demolish};
    r[ActRules::fail] =
        ActRule{ActKind::Fail, 0, 0, FireEdge::Edge, OnFire::Retire};
    r[ActRules::relay] = ActRule{ActKind::Relay, ActRules::relay_at, 0,
                                 FireEdge::Level};
    r[0xEC] = undecoded_rule();
    r[ActRules::voice] = ActRule{ActKind::Voice};
    r[ActRules::sound_loop] = ActRule{ActKind::SoundLoop, 0, 0, FireEdge::Level,
                                      OnFire::None};
    r[ActRules::prox_gate] = ActRule{
        ActKind::ProxGate, 0, static_cast<int>(ActRules::prox_gate_radius),
        FireEdge::Edge, OnFire::Force1};
    r[ActRules::exit_act] = ActRule{ActKind::Exit};
    r[ActRules::prox_chain_a] = ActRule{
        ActKind::ProxChain, static_cast<int>(ActRules::prox_chain_a_radius)};
    r[ActRules::prox_chain_b] = ActRule{
        ActKind::ProxChain, static_cast<int>(ActRules::prox_chain_b_radius)};
    r[ActRules::spawn] = ActRule{ActKind::Spawn};
    r[ActRules::pickup] = ActRule{ActKind::Pickup, 0, 0, FireEdge::Level,
                                  OnFire::None};
    r[ActRules::unknown_1a] = undecoded_rule();

    for (int a = ActRules::light_fade_up_first;
         a <= ActRules::light_fade_down_last; ++a) {
        r[a] = ActRule{ActKind::Light, 0, a};
    }

    for (int a : {0x0A, 0x0C, 0x14, 0x17, 0x2D, 0xFE, 0xFF}) {
        r[a] = ActRule{ActKind::Inert, 0, 0, FireEdge::Edge, OnFire::None};
    }

    r[ActRules::destruct_ramp] = ActRule{ActKind::Destructible, 4};
    r[ActRules::destruct_stage] = ActRule{ActKind::Destructible};
    for (int a = ActRules::hint_first; a <= ActRules::hint_last; ++a) {
        r[a] = ActRule{ActKind::Hint, 0, a - ActRules::hint_first,
                       FireEdge::Edge, OnFire::Retire};
    }

    for (int a = ActRules::objective_first; a <= ActRules::objective_last;
         ++a) {
        r[a] = ActRule{ActKind::Objective, 0, a - ActRules::objective_first,
                       FireEdge::Edge, OnFire::Retire};
    }

    for (const auto& entry : movers()) {
        const MoverSlot& slot = entry.second;
        r[entry.first] = ActRule{ActKind::Mover, slot.p4, slot.p6,
                                 FireEdge::Level, OnFire::Clear, slot.family};
    }

    for (const auto& entry : ActRules::water_acts()) {
        const WaterAct& water = entry.second;
        r[entry.first] =
            ActRule{ActKind::Water, water.delta, water.partner, FireEdge::Edge,
                    water.partner != 0 ? OnFire::Swap : OnFire::Clear};
    }

    for (const auto& entry : ActRules::sound_one_shot()) {
        r[entry.first] =
            ActRule{ActKind::SoundCue, entry.second, 0, FireEdge::Edge};
    }

    return r;
}

const std::unordered_map<int, ActRule>& rules() {
    static const std::unordered_map<int, ActRule> table = build_rules();
    return table;
}

}  // namespace

const std::unordered_map<int, MoverSlot>& ActRules::mover_table() {
    return movers();
}

const std::unordered_map<int, int>& ActRules::sound_one_shot() {
    static const std::unordered_map<int, int> table{
        {0xdb, 40},  {0xdc, 41},  {0xdd, 42},  {0xde, 43},  {0xdf, 44},
        {0xe0, 45},  {0xe1, 46},  {0xe2, 47},  {0xe3, 77},  {0xe4, 93},
        {0xe5, 95},  {0xe6, 109}, {0xe7, 110}, {0xe8, 111}, {0xe9, 112},
        {0xea, 113}, {0xeb, 114},
    };
    return table;
}

const std::unordered_map<int, WaterAct>& ActRules::water_acts() {
    static const std::unordered_map<int, WaterAct> table{
        {0xd6, {0, 0}},     {0xd7, {-170, 0}}, {0xd8, {140, 0}},
        {0xd9, {-112, 0xda}}, {0xda, {112, 0xd9}},
    };
    return table;
}

const ActRule& ActRules::rule(int act) {
    const auto it = rules().find(act);
    return it != rules().end() ? it->second : undecoded_rule();
}

ActRule ActRules::rule(int act, int variant) {
    const ActRule& r = rule(act);
    return variant != 2 && r.kind == ActKind::Light ? not_a_light() : r;
}

bool ActRules::is_mover(int act) {
    return mover_table().find(act) != mover_table().end();
}

bool ActRules::is_destructible(int act) {
    return act == destruct_ramp || act == destruct_stage;
}

bool ActRules::is_prox_chain(int act) {
    return act == prox_chain_a || act == prox_chain_b;
}

bool ActRules::is_trigger(int act) {
    return act == prox_gate || act == prox_chain_a || act == prox_chain_b;
}

std::optional<MoverParams> ActRules::mover(int act) {
    const auto it = mover_table().find(act);
    if (it == mover_table().end()) {
        return std::nullopt;
    }

    const MoverFamily fam = it->second.family;
    int limit = it->second.p6;
    const int p4 = it->second.p4;
    if (limit >= 0x8000) {
        limit -= 0x10000;
    }

    // Slide/swing step +p6 for odd ids and -p6 for even ones; the others flip
    // on a negative limit.
    float sign = (act & 1) != 0 ? 1.0f : -1.0f;
    if (fam != MoverFamily::Rot && fam != MoverFamily::Slide && limit < 0) {
        sign = -sign;
    }

    if (fam == MoverFamily::Jump) {
        // The jump adds the signed p6, parity or not (v1.01 0x13832f).
        sign = limit < 0 ? -1.0f : 1.0f;
    }

    // Slide5F: the accumulator runs to p6 << 4 and the record moves a
    // sixteenth of it, p6 units.
    float span = static_cast<float>(std::abs(limit));
    if (fam == MoverFamily::Rot && limit == 0) {
        span = 2048.0f;
    }

    float speed = 0.0f;
    switch (fam) {
        case MoverFamily::Slide:
            speed = span >= 2048.0f ? slide_speed_fast : slide_speed_slow;
            break;
        case MoverFamily::Slide5F:
            // The free fall's mean over the drop, for listeners; the tick
            // accelerates from rest as 0x1385a0 does.
            speed = std::sqrt(fall_gravity * span / 2.0f);
            break;
        case MoverFamily::Jump:
            speed = 0.0f;
            break;
        case MoverFamily::Rot:
            // The wall monitors' half turn is instant; only the slots with no
            // angle turn at a rate.
            speed = limit == 0 ? rot_speed : 0.0f;
            break;
        case MoverFamily::Swing:
        default:
            speed = swing_speed;
            break;
    }

    return MoverParams{fam, std::clamp(p4, 0, 2), p4, span, sign, speed};
}

const char* ActRules::light_op(int act) {
    switch (act) {
        case light_toggle:
            return "toggle";
        case light_flicker:
            return "flicker";
        case light_strobe:
            return "strobe";
        default:
            return act >= light_fade_up_first && act < 0x10 ? "fade_up"
                                                            : "fade_down";
    }
}

}  // namespace skynet::behaviour
