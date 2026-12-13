#include "formats/ais_data.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <deque>
#include <set>
#include <utility>

namespace skynet::formats {
namespace {

/// Parameter-block indices per AI state (the Godot generator's LAYOUT).
struct Layout {
    int speed = -1;
    int near = -1;
    int turn = -1;
    int axis = -1;
    int a_min = -1;
    int a_max = -1;
    int range = -1;
    int alt = -1;
    int v_accel = -1;
    int avoid = -1;
    int f_speed = -1;
    std::optional<std::array<int, 8>> fire;
    int script = -1;
    int events = -1;
    int engine = -1;
    int shape = -1;
};

Layout make_layout(int speed, int near, int turn, int axis, int a_min,
                   int a_max, int range, int alt, int v_accel, int avoid,
                   int f_speed, std::optional<std::array<int, 8>> fire,
                   int script, int events, int engine, int shape = -1) {
    Layout layout;
    layout.speed = speed;
    layout.near = near;
    layout.turn = turn;
    layout.axis = axis;
    layout.a_min = a_min;
    layout.a_max = a_max;
    layout.range = range;
    layout.alt = alt;
    layout.v_accel = v_accel;
    layout.avoid = avoid;
    layout.f_speed = f_speed;
    layout.fire = fire;
    layout.script = script;
    layout.events = events;
    layout.engine = engine;
    layout.shape = shape;
    return layout;
}

const std::map<int, Layout>& layouts() {
    static const std::map<int, Layout> table = {
        {7, make_layout(4, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1,
                        std::array<int, 8>{11, 12, 13, 14, 15, 18, 19, 16}, 26,
                        29, -1, 5)},
        {6, make_layout(4, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1,
                        std::array<int, 8>{12, 13, 14, 15, 16, 19, 20, 17}, 21,
                        -1, -1, 5)},
        {2, make_layout(-1, -1, 7, 4, 5, 6, 8, -1, -1, -1, -1,
                        std::array<int, 8>{12, 13, 14, 15, 16, 19, 20, 17}, -1,
                        -1, -1)},
        {8, make_layout(-1, -1, 7, 4, 5, 6, 8, -1, -1, -1, -1,
                        std::array<int, 8>{12, 13, 14, 15, 16, 19, 20, 17}, 24,
                        27, -1)},
        {9, make_layout(4, -1, 5, -1, -1, -1, -1, 6, 7, 8, 9,
                        std::array<int, 8>{17, 18, 19, 20, 21, 24, 25, 22}, 14,
                        -1, 26)},
        {13, make_layout(-1, -1, 5, -1, -1, -1, -1, -1, -1, -1, -1,
                         std::nullopt, 12, -1, 22)},
        {10, make_layout(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                         std::nullopt, 6, -1, -1)},
    };
    return table;
}

using OpHandler = std::pair<AisOpKind, AisCompare>;

// v1.00 handler addresses; a build adds its code_shift.
const std::map<std::uint32_t, OpHandler>& op_handlers() {
    static const std::map<std::uint32_t, OpHandler> table = {
        {0x12A572, {AisOpKind::If, AisCompare::Le}},
        {0x12A586, {AisOpKind::If, AisCompare::Lt}},
        {0x12A59A, {AisOpKind::If, AisCompare::Gt}},
        {0x12A5AE, {AisOpKind::If, AisCompare::Eq0}},
        {0x12A5C1, {AisOpKind::If, AisCompare::Ne0}},
        {0x12A5D4, {AisOpKind::Goto, AisCompare::None}},
        {0x12A5D9, {AisOpKind::Wait, AisCompare::None}},
        {0x12A60C, {AisOpKind::Anim, AisCompare::None}},
        {0x12A640, {AisOpKind::Sound, AisCompare::None}},
        {0x12A668, {AisOpKind::Set, AisCompare::None}},
        {0x12A682, {AisOpKind::SetFn, AisCompare::None}},
        {0x12A69E, {AisOpKind::Add, AisCompare::None}},
    };
    return table;
}

const std::map<std::uint32_t, AisPredicate>& predicate_handlers() {
    static const std::map<std::uint32_t, AisPredicate> table = {
        {0x12A6B8, AisPredicate::See},
        {0x12A6E9, AisPredicate::Distance},
        {0x12A6FD, AisPredicate::Bearing},
        {0x12A75A, AisPredicate::BearingAbs},
        {0x12A7AB, AisPredicate::Random},
        {0x12A789, AisPredicate::AngleToPlayer},
        {0x12A7C4, AisPredicate::AnimFlags},
        {0x12A7D0, AisPredicate::Flags},
    };
    return table;
}

bool is_pointer(std::int64_t raw) {
    return raw > 0x10000 && raw < 0x40000;
}

}  // namespace

const AisData::Build& AisData::v100() {
    static const Build build{"1.00", 0x44D00, 0x40728, 0};
    return build;
}

const AisData::Build& AisData::v101() {
    static const Build build{"1.01", 0x44E00, 0x40828, 0x500};
    return build;
}

AisData::AisData(const LeExecutable& exe, const Build& build)
    : exe_(exe), tables_(build) {
    read_types();
    read_ammo();
}

AisData::AisData(const Build& build, std::vector<EnemyType> types,
                 std::vector<AmmoType> ammo, std::vector<AisOp> ops,
                 std::vector<AisAnimBlock> anims)
    : tables_(build),
      types_(std::move(types)),
      ammo_(std::move(ammo)) {
    for (const AisOp& op : ops) {
        ops_[op.va] = op;
    }
    for (const AisAnimBlock& block : anims) {
        anims_[block.va] = block;
    }
}

std::optional<AisData> AisData::parse(ByteSpan exe_bytes) {
    const std::optional<LeExecutable> exe = LeExecutable::parse(exe_bytes);
    if (!exe) {
        return std::nullopt;
    }
    const Build* build = nullptr;
    if (exe->skynet_version() && *exe->skynet_version() == "1.01") {
        build = &v101();
    } else if (exe->skynet_version() && *exe->skynet_version() == "1.00") {
        build = &v100();
    }
    if (build == nullptr || !exe->contains(build->enemy_table, record_size)) {
        return std::nullopt;
    }
    return AisData(*exe, *build);
}

void AisData::read_types() {
    for (int i = 0; i < 256; ++i) {
        const std::uint32_t base =
            tables_.enemy_table + static_cast<std::uint32_t>(record_size * i);
        if (!exe_->contains(base, record_size)) {
            break;
        }
        std::array<std::uint32_t, 7> record{};
        for (int k = 0; k < 7; ++k) {
            record[static_cast<std::size_t>(k)] =
                exe_->u32(base + static_cast<std::uint32_t>(4 * k));
        }
        if (record[0] == 0) {
            break;
        }
        types_.push_back(read_type(i, record));
    }
}

EnemyType AisData::read_type(
    int index, const std::array<std::uint32_t, 7>& rec) {
    EnemyType type;
    type.index = index;
    type.record.assign(rec.begin(), rec.end());

    type.model_file = exe_->c_string(rec[0] + pointer_base + 4);
    type.state = static_cast<int>(rec[2]);

    type.params.assign(param_count, 0);
    if (rec[5] != 0) {
        for (int k = 0; k < param_count; ++k) {
            type.params[static_cast<std::size_t>(k)] = exe_->i32(
                rec[5] + pointer_base + static_cast<std::uint32_t>(4 * k));
        }
    }
    const std::vector<int>& p = type.params;

    const auto layout_it = layouts().find(type.state);
    const Layout layout =
        layout_it != layouts().end() ? layout_it->second : Layout{};
    const auto field = [&p](int position) -> std::optional<int> {
        return position >= 0 ? std::optional<int>(p[position]) : std::nullopt;
    };

    if (layout.fire) {
        const std::array<int, 8>& fi = *layout.fire;
        if (p[fi[5]] > 0 && p[fi[6]] > 0) {
            type.fire = AisFire{p[fi[0]], p[fi[1]], p[fi[2]], p[fi[3]],
                                p[fi[4]], p[fi[5]], p[fi[6]], p[fi[7]]};
        }
    }

    // A hover's or walker's shape record {x, y, z, r}: |y| lifts the trail
    // point to its origin (0x1375e6, 0x13c69b).
    std::optional<int> shape;
    if (layout.shape >= 0 && is_pointer(p[layout.shape])) {
        shape = std::abs(exe_->i32(static_cast<std::uint32_t>(p[layout.shape]) +
                                   pointer_base + 4));
    }

    if (layout.script >= 0 && is_pointer(p[layout.script])) {
        type.script_va =
            static_cast<std::uint32_t>(p[layout.script]) + pointer_base;
        decode_script(*type.script_va);
    }

    if (layout.events >= 0 && is_pointer(p[layout.events])) {
        const std::uint32_t events_va =
            static_cast<std::uint32_t>(p[layout.events]) + pointer_base;
        for (int k = 0; k < 80; k += 2) {
            const int frame =
                exe_->i32(events_va + static_cast<std::uint32_t>(4 * k));
            if (frame == -1) {
                break;
            }
            type.events.push_back(AisFrameEvent{
                frame, exe_->i32(events_va +
                                 static_cast<std::uint32_t>(4 * k + 4))});
        }
    }

    if (layout.engine >= 0 && p[layout.engine] == 5) {
        type.engine_sound = p[layout.engine + 1];
    }

    // Death spec (+0x10): 0/1 none, else -> {kind, arg}: kind 0 one debris
    // type, kind 1 a list of 32-byte {continue, type, ox, oy, oz, ...}
    // entries (at most 12 read, as the port does).
    if (rec[4] > 1) {
        const std::uint32_t death_va = rec[4] + pointer_base;
        const int kind = exe_->i32(death_va);
        const int arg = exe_->i32(death_va + 4);
        type.death_kind = kind;
        if (kind == 0) {
            type.death.push_back(EnemyDeathPart{arg, 0, 0, 0});
        } else if (kind == 1) {
            std::uint32_t list = static_cast<std::uint32_t>(arg) + pointer_base;
            for (int k = 0; k < 12; ++k, list += 32) {
                type.death.push_back(EnemyDeathPart{
                    exe_->i32(list + 4), exe_->i32(list + 8),
                    exe_->i32(list + 12), exe_->i32(list + 16)});
                if (exe_->i32(list) == 0) {
                    break;
                }
            }
        }
    }

    if (rec[3] != 0) {
        std::uint32_t segment = rec[3] + pointer_base;
        for (int k = 0; k < 16 && exe_->contains(segment, 32); ++k,
                 segment += 32) {
            type.segments.push_back(EnemySegment{
                exe_->i32(segment + 4), exe_->i32(segment + 8),
                exe_->i32(segment + 12), exe_->i32(segment + 16),
                exe_->i32(segment + 20), exe_->i32(segment + 24),
                exe_->i32(segment + 28)});
            if (exe_->i32(segment) == 0) {
                break;
            }
        }
    }

    std::string lower = type.model_file;
    for (char& c : lower) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    std::string name;
    for (std::size_t i = 0; i < lower.size();) {
        if (lower.compare(i, 3, ".3d") == 0) {
            i += 3;
        } else {
            name.push_back(lower[i]);
            ++i;
        }
    }
    type.name = name;

    type.hit_points = std::clamp(p[0], 0, 0x7FFF);
    type.speed = field(layout.speed);
    type.near = field(layout.near);
    type.turn = field(layout.turn);
    type.axis = field(layout.axis);
    type.angle_min = field(layout.a_min);
    type.angle_max = field(layout.a_max);
    type.range = field(layout.range);
    type.altitude = field(layout.alt);
    type.vertical_accel = field(layout.v_accel);
    type.avoid_radius = field(layout.avoid);
    type.forward_speed = field(layout.f_speed);
    type.shape_height = shape;
    return type;
}

void AisData::decode_script(std::uint32_t start) {
    std::vector<std::uint32_t> work;
    work.push_back(start);
    while (!work.empty()) {
        const std::uint32_t va = work.back();
        work.pop_back();
        if (ops_.find(va) != ops_.end()) {
            continue;
        }
        if (!exe_->contains(va, 16)) {
            AisOp op;
            op.va = va;
            ops_[va] = op;
            continue;
        }
        const std::uint32_t fn = exe_->u32(va) + pointer_base;
        const int a = exe_->i32(va + 4);
        const int b = exe_->i32(va + 8);
        const int c = exe_->i32(va + 12);
        const auto handler =
            op_handlers().find(fn - tables_.code_shift);
        if (handler == op_handlers().end()) {
            AisOp op;
            op.va = va;
            op.handler = fn;
            op.a = a;
            op.b = b;
            op.c = c;
            ops_[va] = op;
            continue;
        }

        const AisOpKind kind = handler->second.first;
        const AisCompare compare = handler->second.second;
        AisOp op;
        op.va = va;
        op.kind = kind;
        op.handler = fn;
        op.a = a;
        op.b = b;
        op.c = c;
        op.compare = compare;
        switch (kind) {
            case AisOpKind::If:
                op.predicate = predicate(a);
                op.predicate_handler =
                    static_cast<std::uint32_t>(a) + pointer_base;
                op.target = static_cast<std::uint32_t>(c) + pointer_base;
                break;
            case AisOpKind::Goto:
                op.target = static_cast<std::uint32_t>(a) + pointer_base;
                break;
            case AisOpKind::SetFn:
                op.predicate = predicate(b);
                op.predicate_handler =
                    static_cast<std::uint32_t>(b) + pointer_base;
                break;
            case AisOpKind::Anim:
                op.anim_va = static_cast<std::uint32_t>(a) + pointer_base;
                break;
            default:
                break;
        }
        ops_[va] = op;

        switch (kind) {
            case AisOpKind::If:
                work.push_back(op.target);
                work.push_back(op.next());
                break;
            case AisOpKind::Goto:
                work.push_back(op.target);
                break;
            case AisOpKind::Anim:
                decode_anim(op.anim_va);
                work.push_back(op.next());
                break;
            default:
                work.push_back(op.next());
                break;
        }
    }
}

AisPredicate AisData::predicate(int raw) const {
    const std::uint32_t key = static_cast<std::uint32_t>(raw) + pointer_base -
                              tables_.code_shift;
    const auto found = predicate_handlers().find(key);
    return found != predicate_handlers().end() ? found->second
                                               : AisPredicate::Unknown;
}

void AisData::decode_anim(std::uint32_t va) {
    if (anims_.find(va) != anims_.end() || !exe_->contains(va, 14)) {
        return;
    }
    AisAnimBlock block;
    block.va = va;
    block.type = exe_->u32(va);
    block.count = exe_->u32(va + 4);
    block.raw_fps = exe_->u32(va + 8);
    block.flags = exe_->u16(va + 12);
    std::uint32_t p = va + 14;
    for (int k = 0; k < 128 && exe_->contains(p, 4); ++k, p += 4) {
        const AisAnimFrame frame{exe_->u16(p), exe_->u16(p + 2)};
        block.frames.push_back(frame);
        if ((frame.flags & 1) != 0) {
            break;
        }
    }
    anims_[va] = std::move(block);
}

void AisData::read_ammo() {
    const std::uint32_t family1 = 0xF3414 + tables_.code_shift;
    const std::uint32_t family2 = 0xF344D + tables_.code_shift;
    for (int i = 0; i < ammo_count; ++i) {
        const std::uint32_t base =
            tables_.ammo_table + static_cast<std::uint32_t>(ammo_stride * i);
        if (!exe_->contains(base, ammo_stride)) {
            break;
        }
        const std::uint32_t callback = exe_->u32(base);
        const std::uint32_t model = exe_->u32(base + 4);
        std::string model_name;
        if (is_pointer(model)) {
            model_name = exe_->c_string(model + pointer_base + 4);
            for (char& c : model_name) {
                c = static_cast<char>(
                    std::toupper(static_cast<unsigned char>(c)));
            }
        }
        const int bank = exe_->i32(base + 8);

        AmmoType ammo;
        ammo.index = i;
        ammo.callback = callback;
        ammo.family = callback == family1 ? 1 : callback == family2 ? 2 : 0;
        ammo.model = model_name;
        ammo.impact_bank = bank > 0 ? bank >> 7 : 0;
        ammo.damage = exe_->i32(base + 0xC);
        ammo.blast_radius = exe_->i32(base + 0x10);
        ammo.life_ticks = exe_->i32(base + 0x18);
        ammo.fire_sound = exe_->i32(base + 0x1C);
        ammo.impact_sound = exe_->i32(base + 0x20);
        ammo_.push_back(std::move(ammo));
    }
}

std::vector<AisOp> AisData::script_ops(std::uint32_t start) const {
    std::vector<AisOp> order;
    std::set<std::uint32_t> seen{start};
    std::deque<std::uint32_t> queue{start};
    while (!queue.empty()) {
        const std::uint32_t va = queue.front();
        queue.pop_front();
        const auto found = ops_.find(va);
        if (found == ops_.end()) {
            continue;
        }
        const AisOp& op = found->second;
        order.push_back(op);

        std::vector<std::uint32_t> next;
        switch (op.kind) {
            case AisOpKind::End:
                break;
            case AisOpKind::If:
                next = {op.next(), op.target};
                break;
            case AisOpKind::Goto:
                next = {op.target};
                break;
            default:
                next = {op.next()};
                break;
        }
        for (std::uint32_t candidate : next) {
            if (seen.insert(candidate).second) {
                queue.push_back(candidate);
            }
        }
    }
    return order;
}

}  // namespace skynet::formats
