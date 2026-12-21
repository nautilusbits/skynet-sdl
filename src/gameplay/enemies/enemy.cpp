// Port of SkyNet.Game/Enemies/Enemy.cs.

#include "gameplay/enemies/enemy.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <unordered_set>

#include "retroeng/physics/intersect.h"
#include "core/interpolation.h"
#include "world/collision/finite_push.h"

namespace skynet::enemies {
namespace {

constexpr float tau = 6.28318530717958647692f;
constexpr float pi = 3.14159265358979323846f;

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool contains(const std::unordered_set<std::string>& set,
              const std::string& name) {
    return set.find(lower(name)) != set.end();
}

/// System.Numerics' Vector3.Min / Vector3.Max on component axes (a part's
/// frame-0 bounds), where the C# code starts from float extremes.
constexpr float float_max = 3.402823466e+38F;
constexpr float float_min = -3.402823466e+38F;

/// DOS's angle wrap: into (-pi, pi].
float wrap(float a) {
    a = std::fmod(a, tau);
    if (a > pi) a -= tau;
    if (a < -pi) a += tau;
    return a;
}

float approach(float cur, float target, float step) {
    const float d = wrap(target - cur);
    return std::fabs(d) <= step ? target : cur + (d < 0.0f ? -step : step);
}

/// surface_at's column: this far above and below the point.
constexpr float surface_up = 6000.0f;
constexpr float surface_down = 20000.0f;
/// A hover keeps its origin this far under a ceiling: the eye and a margin
/// below it.
constexpr float ceiling_gap = Enemy::eye_height + 20.0f;
/// A segment and a hover look from 0xF over their record (0x13c4da).
constexpr float segment_eye = 15.0f;
/// A hover looks at this over his feet: half his eye's height (0x137599).
constexpr float hover_look = 37.0f;
/// The hover table's motion kind (dw27), the bob's rate (dw28) and step
/// (dw29); kind 1 bobs.
constexpr std::size_t motion_kind = 27;
constexpr std::size_t bob_rate = 28;
constexpr std::size_t bob_step = 29;
constexpr int bob_kind = 1;
/// Kind 3, the flying mine: it arms (sound dw31) within dw30 of his eye and
/// blows within dw29.
constexpr int mine_kind = 3;
constexpr std::size_t mine_reach = 29;
constexpr std::size_t arm_range = 30;
constexpr std::size_t arm_sound = 31;
/// The frames a second the bob's per-frame step counts at (DOS's 35).
constexpr float bob_fps = 35.0f;
/// A hover's frame flags without a script (dw26) and its outdoor height cap
/// over the ground (dw10).
constexpr std::size_t hover_flags = 26;
constexpr std::size_t hover_ceiling = 10;
/// An HK's motion kind (dw26, 0x13cf00 at 0x13cdda); kind 4 bombs: in dw27
/// of his eye, a roll under dw28, ammo dw32 let go dw30 under it, sound 7.
constexpr std::size_t hk_motion_kind = 26;
constexpr int bomb_kind = 4;
constexpr std::size_t bomb_range = 27;
constexpr std::size_t bomb_rate = 28;
constexpr std::size_t bomb_drop = 30;
constexpr std::size_t bomb_ammo = 32;
constexpr int bomb_sound = 7;
/// The bomb's range counts his height an eighth (sar edx, 3).
constexpr float bomb_height_share = 1.0f / 8.0f;
/// A CLASSIC HK's flight (0x13cb00, its fields at ESI+0x18 = dw4 on): speed
/// change (u/s^2), turn cap and turn change (2048 a turn), lowest height over
/// the ground + 100, climb change (u/s^2), obstacle reach.
constexpr std::size_t hk_accel = 4;
constexpr std::size_t hk_turn_max = 5;
constexpr std::size_t hk_turn_accel = 6;
constexpr std::size_t hk_floor = 7;
constexpr std::size_t hk_climb_accel = 8;
constexpr std::size_t hk_avoid = 9;
/// The script's target speed (SET 56).
constexpr int hk_speed_var = 56;
/// Its climbs (u/s, DOS Y down: 0xfa, 0xfffffed4) and the bands round them.
constexpr float hk_sink = 250.0f;
constexpr float hk_climb = 300.0f;
constexpr float hk_floor_margin = 100.0f;
constexpr float hk_overlap_climb = 100.0f;
constexpr float hk_overlap_hold = -50.0f;
/// The target speed while it climbs or sinks (0x13cd2d).
constexpr float hk_climbing_speed = 400.0f;
/// The obstacle probe's second ray: this far under the origin.
constexpr float hk_belly = 100.0f;
/// A hover takes the next trail point within this of its own.
constexpr float trail_reach = 15.0f;
/// A hover's free step takes the point this many newer, a slid one older, a
/// blocked one older (0x137728, 0x13770e, 0x1376e1); a walker's free and
/// slid steps as the hover's (0x13c7df, 0x13c7c5).
constexpr int free_ahead = 2;
constexpr int slid_back = 1;
constexpr int blocked_back = 3;
/// A slide shorter than this is head on.
constexpr float min_slide = 1e-3f;
/// A hover's collision balls round its record (dw8's shape: globe and drone
/// one of 15).
constexpr float ball_radius = 15.0f;
constexpr float scout_radius = 90.0f;
constexpr float flencer_radius = 20.0f;
constexpr float flencer_ball = 15.0f;
constexpr float tank_ball = 20.0f;
/// A walker takes the next trail point within this (flat) of its own.
constexpr float walker_reach = 25.0f;
/// DOS's eye over the feet (0xd49b4); a walker aims 18 under it (0x13c8ac).
constexpr float dos_eye = 75.0f;
constexpr float walker_aim_drop = 18.0f;
/// Fire's close gate (0x137d3a): within 140 and 45 degrees.
constexpr float close_range = 140.0f;
constexpr float close_cos = 0xb504 / 65536.0f;
/// DOS's 16.16 fixed point one.
constexpr float fixed1 = 65536.0f;
/// The fire roll: rand & 0x3ff.
constexpr int roll_range = 1024;
/// A save's per-segment look byte: bits 0-1 the counter, then these.
constexpr std::uint8_t sense_perceived = 4;
constexpr std::uint8_t sense_alerted = 8;
constexpr std::uint8_t sense_swapped = 16;
/// Segments a save's bit set holds.
constexpr std::size_t gone_bits_max = 64;

/// 0x13c2d1: the model radius rounded to whole units.
int rounded_radius(float pad) {
    return (static_cast<int>(pad * 256.0f) + 0x80) >> 8;
}

int round_to_int(float value) {
    // MathF.Round: to the nearest, ties to even.
    return static_cast<int>(std::nearbyint(value));
}

/// Places a part and everything under it from its parent's world matrix (the
/// C# UpdateTransforms' local Place).
void place(EnemyPart& part) {
    part.world = part.local() * part.parent->world;
    for (const auto& child : part.children) {
        place(*child);
    }
}

}  // namespace

RobotId next_robot_id() {
    // From 1: 0 is no robot.
    static std::atomic<std::uint64_t> last{0};
    return RobotId{last.fetch_add(1, std::memory_order_relaxed) + 1};
}

const PlayerTrail& EnemyContext::trail() const {
    static const PlayerTrail none;
    return none;
}

void EnemyContext::bomb(Enemy& robot, int ammo_type, const retroeng::Vec3& at) {
    shoot(robot, ammo_type, at, retroeng::Vec3{0.0f, -1.0f, 0.0f},
          Enemy::bomb_speed);
}

float EnemyContext::blast_strength(int) const { return 0.0f; }

retroeng::SimRandom EnemyContext::new_improved_rng() {
    return retroeng::SimRandom(mix(all().size()));
}

bool EnemyContext::heard(const retroeng::Vec3&, int&, retroeng::Vec3&) const {
    return false;
}

void EnemyContext::alarm(const Enemy&) {}

void EnemyContext::witness(const Enemy&) {}

std::uint64_t EnemyContext::mix(std::uint64_t x) {
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

Enemy::Enemy(EnemyContext& ctx, int type, const retroeng::Vec3& position,
             float yaw, int marker_offset)
    : ctx_(&ctx),
      type_index_(type),
      type_(type >= 0 && static_cast<std::size_t>(type) < ctx.ais().types().size()
                ? &ctx.ais().types()[static_cast<std::size_t>(type)]
                : nullptr),
      position_(position),
      yaw_(yaw),
      marker_offset_(marker_offset),
      root_rest_yaw_(yaw),
      improved_rng_(ctx.new_improved_rng()),
      post_(position) {
    root_tilt_ = tilt(type_);
    sense_count_ = ctx.next_sense_phase();
    const std::string model_file = type_ != nullptr ? type_->model_file : "";
    const std::string look = type_ != nullptr ? type_->look : "";
    root_ = std::make_unique<EnemyPart>(type, type_,
                                        ctx.models().get(model_file, look),
                                        nullptr, retroeng::Vec3::zero(), 0.0f,
                                        0.0f, 0.0f);
    add_segments(*root_, 0);
    segments_ = root_->walk();
    for (EnemyPart* p : segments_) {
        p->robot = this;
        if (p != root_.get()) {
            // 0x129a9d deals each segment's actor its own (0x12a57e).
            p->sense_count = ctx.next_sense_phase();
        }

        if (p->is_turret()) {
            turrets_.push_back(p);
        } else if (p != root_.get() && p->is_machine() &&
                   p->model != nullptr && p->model->frames > 1) {
            p->brain = std::make_unique<AisBrain>(ctx.ais(), p->type_index,
                                                  ctx.rng());
            machines_.push_back(p);
        }
    }

    static const std::unordered_set<std::string> stationary = {
        "smltrrt", "guntwr1", "guntwr3", "hvytrrt", "hvytrrt2",
        "hvytrrt3", "smlcanon", "smlplsm", "tribrrl", "msslpodr",
        "msslpodl", "hvyplsm", "hvybrrl", "hmslpodl", "hmslpodr",
        "bosstrrt", "bossgun", "grabbase"};
    static const std::unordered_set<std::string> flying = {
        "globe", "drone", "scout", "hvrtnk", "hk_ftr", "hk_bmbr", "flencer"};
    static const std::unordered_set<std::string> passive = {"boxtrck"};

    const std::string name = type_ != nullptr ? type_->name : "";
    is_stationary_ = contains(stationary, name);
    is_flying_ = contains(flying, name);
    is_passive_ = contains(passive, name);
    root_->hp = max_hp_ = type_ != nullptr ? static_cast<float>(type_->hit_points)
                                     : 60.0f;
    move_speed_ = type_ != nullptr && type_->speed && *type_->speed > 0
                      ? static_cast<float>(*type_->speed)
                      : 480.0f;
    if (state() == 7) {
        const float ws = walk_speed_of(name);
        if (ws > 0.0f) {
            move_speed_ = ws;
        }
    }

    turn_rate_ = type_ != nullptr && type_->turn && *type_->turn > 0
                     ? static_cast<float>(*type_->turn) / 2048.0f * tau
                     : default_turn;
    foot_offset_ = std::min(root_->model != nullptr ? root_->model->foot_y
                                                    : 0.0f,
                            0.0f);
    if (type_ != nullptr) {
        brain_ = std::make_unique<AisBrain>(ctx.ais(), type, ctx.rng());
    }
    update_transforms();
    keep_pose();  // first frames draw it where it stands, not from the origin
    fit_bounds();
    if (brain_ != nullptr && brain_->has_script()) {
        brain_->update(0.0f, AisSenses::none());
        root_->frame = clamp_frame(*root_, brain_->frame());
    }
}

Enemy::~Enemy() = default;

std::string Enemy::name() const {
    return type_ != nullptr ? type_->name : "type" + std::to_string(type_index_);
}

void Enemy::add_segments(EnemyPart& parent, int depth) {
    if (depth >= 4 || parent.type == nullptr) {
        return;
    }

    const formats::AisData& ais = ctx_->ais();
    for (const formats::EnemySegment& seg : parent.type->segments) {
        if (seg.child_type < 0 ||
            static_cast<std::size_t>(seg.child_type) >= ais.types().size()) {
            continue;
        }

        const formats::EnemyType& t =
            ais.types()[static_cast<std::size_t>(seg.child_type)];
        auto part = std::make_unique<EnemyPart>(
            seg.child_type, &t, ctx_->models().get(t.model_file, t.look),
            &parent, retroeng::Vec3{static_cast<float>(seg.x),
                                    static_cast<float>(-seg.y),
                                    static_cast<float>(-seg.z)},
            static_cast<float>(formats::MapFile::angle_radians(seg.yaw)),
            static_cast<float>(formats::MapFile::angle_radians(seg.pitch)),
            static_cast<float>(formats::MapFile::angle_radians(seg.roll)));
        EnemyPart* raw = parent.add(std::move(part));
        add_segments(*raw, depth + 1);
    }
}

void Enemy::update_transforms() {
    root_->world = retroeng::Mat4::create_rotation_y(yaw_) * root_tilt_ *
                   retroeng::Mat4::create_translation(
                       position_ + retroeng::Vec3{0.0f, bob_, 0.0f});
    for (const auto& child : root_->children) {
        place(*child);
    }
}

void Enemy::fit_bounds() {
    const retroeng::Mat4 inverse =
        retroeng::Mat4::create_translation(-position_) *
        retroeng::Mat4::create_rotation_y(-yaw_);
    retroeng::Vec3 lo{float_max, float_max, float_max};
    retroeng::Vec3 hi{float_min, float_min, float_min};
    for (EnemyPart* p : root_->walk()) {
        if (p->model == nullptr) {
            continue;
        }

        const retroeng::Mat4 to_root = p->world * inverse;
        const retroeng::Vec3 a = p->model->bounds.min;
        const retroeng::Vec3 b = p->model->bounds.max;
        for (int i = 0; i < 8; ++i) {
            const retroeng::Vec3 corner{
                (i & 1) != 0 ? b.x : a.x,
                (i & 2) != 0 ? b.y : a.y,
                (i & 4) != 0 ? b.z : a.z};
            const retroeng::Vec3 q = to_root.transform_point(corner);
            lo = retroeng::min(lo, q);
            hi = retroeng::max(hi, q);
        }
    }

    if (lo.x > hi.x) {
        lo = retroeng::Vec3{-30.0f, -30.0f, -30.0f};
        hi = retroeng::Vec3{30.0f, 30.0f, 30.0f};
    }

    const retroeng::Vec3 size = hi - lo;
    half_size_ = size * 0.5f;
    bounds_centre_ = (lo + hi) * 0.5f;
    body_height_ = size.y;
    body_size_ = std::max(size.x, std::max(size.y, size.z));
    radius_ = std::max(body_size_ * 0.5f * hit_margin, hit_min);
}

int Enemy::clamp_frame(const EnemyPart& part, int frame) {
    return std::clamp(frame, 0,
                      std::max(0, (part.model != nullptr ? part.model->frames
                                                         : 1) -
                                      1));
}

retroeng::Vec3 Enemy::centre() const {
    return position_ + retroeng::Vec3{0.0f, bob_, 0.0f} +
           retroeng::Mat4::create_rotation_y(yaw_).transform_point(
               bounds_centre_);
}

retroeng::Vec3 Enemy::forward() const {
    return {-std::sin(yaw_), 0.0f, -std::cos(yaw_)};
}

// ------------------------------------------------------------------ lifecycle

void Enemy::make_dormant(float distance) {
    dormant_distance_ = std::max(distance, 1.0f);
}

void Enemy::hide_until_spawned() { hidden_ = true; }

bool Enemy::retire() {
    if (dead_) {
        return false;
    }

    dead_ = true;
    death_act_ = 0xFF;
    return true;
}

bool Enemy::spawn_in() {
    if (!hidden_ || dead_) {
        return false;
    }

    hidden_ = false;
    keep_pose();  // no glide from where it hid
    return true;
}

RobotSnapshot Enemy::snapshot() const {
    RobotSnapshot s;
    s.marker_offset = marker_offset_;
    s.spawn_source = spawn_source_;
    s.position = position_;
    s.yaw = yaw_;
    s.hp = root_->hp;
    s.dead = dead_;
    s.hidden = hidden_;
    s.dormant_distance = dormant_distance_;
    s.death_act = death_act_;
    s.init_done = init_done_;
    s.alert = alert_;
    s.sense_count = sense_count_;
    s.perceived = perceived_;
    s.parts = parts_hp();
    s.gone = gone_bits();
    s.senses = parts_senses();
    s.node = node_;
    s.node_stamp = node_stamp_;
    s.memory = save_memory();
    return s;
}

std::vector<std::uint8_t> Enemy::parts_senses() const {
    std::vector<std::uint8_t> out;
    out.reserve(segments_.size());
    for (const EnemyPart* p : segments_) {
        std::uint8_t b = p->muzzle_swapped ? sense_swapped : 0;
        if (p != root_.get()) {
            b |= static_cast<std::uint8_t>(p->sense_count & 3);
            b |= p->perceived ? sense_perceived : 0;
            b |= p->alerted ? sense_alerted : 0;
        }
        out.push_back(b);
    }
    return out;
}

std::optional<std::vector<float>> Enemy::parts_hp() const {
    for (std::size_t i = 1; i < segments_.size(); ++i) {
        const EnemyPart& p = *segments_[i];
        if (!p.gone && p.hp == p.full_hp()) {
            continue;
        }

        std::vector<float> hp;
        for (const EnemyPart* q : segments_) {
            hp.push_back(q->hp);
        }
        return hp;
    }

    return std::nullopt;
}

std::uint64_t Enemy::gone_bits() const {
    std::uint64_t bits = 0;
    for (std::size_t i = 0; i < segments_.size() && i < gone_bits_max; ++i) {
        if (segments_[i]->gone) {
            bits |= std::uint64_t{1} << i;
        }
    }
    return bits;
}

void Enemy::shoot_off(std::uint64_t bits) {
    for (std::size_t i = 1; i < segments_.size() && i < gone_bits_max; ++i) {
        if ((bits & std::uint64_t{1} << i) != 0) {
            segments_[i]->gone = true;
        }
    }
}

void Enemy::restore_parts(const RobotSnapshot& s) {
    const std::size_t n = segments_.size();
    const bool senses = s.senses && s.senses->size() == n;
    root_->muzzle_swapped =
        senses && !s.senses->empty() && ((*s.senses)[0] & sense_swapped) != 0;
    for (std::size_t i = 1; i < n; ++i) {
        EnemyPart& p = *segments_[i];
        p.hp = s.parts && s.parts->size() == n ? (*s.parts)[i] : p.full_hp();
        p.gone = i < gone_bits_max && (s.gone & std::uint64_t{1} << i) != 0;
        if (!senses) {
            p.perceived = false;
            p.alerted = false;
            p.muzzle_swapped = false;
            continue;
        }

        const std::uint8_t b = (*s.senses)[i];
        p.sense_count = b & 3;
        p.perceived = (b & sense_perceived) != 0;
        p.alerted = (b & sense_alerted) != 0;
        p.muzzle_swapped = (b & sense_swapped) != 0;
    }
}

bool Enemy::restore(const RobotSnapshot& s) {
    const bool died = !dead_ && s.dead;
    position_ = s.position;
    yaw_ = s.yaw;
    root_->hp = s.hp;
    restore_parts(s);
    dead_ = s.dead;
    hidden_ = s.hidden;
    dormant_distance_ = s.dormant_distance;
    death_act_ = s.death_act;
    init_done_ = s.init_done;
    alert_ = s.alert;
    sense_count_ = s.sense_count & 3;
    perceived_ = s.perceived;
    node_ = s.node > 0 && s.node < PlayerTrail::length ? s.node : 0;
    node_stamp_ = s.node_stamp;
    load_memory(s.memory);
    update_transforms();
    keep_pose();  // no glide from the pose before the restore
    return died;
}

// ------------------------------------------------------------------ the tick

void Enemy::settle() {
    if (init_done_ || dead_ || hidden_ || on_path_) {
        return;
    }

    if (!is_flying_ && !is_stationary_) {
        snap_to_ground(true);
    }

    init_done_ = true;
}

void Enemy::tick(float dt, const std::optional<retroeng::Vec3>& player) {
    if (dead_ || hidden_ || on_path_) {
        return;
    }

    settle();

    if (dormant_distance_ > 0.0f) {
        // State 12 (0x14305e): within sub+2 of his eye (3D, 0x13bf00) it
        // wakes as its own type; till then nothing runs.
        if (player &&
            retroeng::distance(position_, eye_of(*player)) <=
                dormant_distance_) {
            dormant_distance_ = 0.0f;
            ctx_->woke(*this, *player);
        }
        return;
    }

    bob(dt);
    update_transforms();
    const AisSenses senses = sense(player);
    for (std::size_t i = 1; ctx_->frame_due() && i < segments_.size(); ++i) {
        // 0x129d71 counts every segment's actor down each frame (0x12a599).
        EnemyPart& p = *segments_[i];
        p.sense_count = p.sense_count == 0 ? 3 : p.sense_count - 1;
    }
    sees_ = senses.see;
    if (ctx_->ai() == RobotAi::Improved) {
        remember(dt, senses, player);
    }

    if (brain_ != nullptr) {
        brain_->update(dt, senses, anim_step(senses.see, player), clock());
        if (brain_->frame_changed()) {
            root_->frame = clamp_frame(*root_, brain_->frame());
        } else if (brain_->anim() == nullptr && root_->model != nullptr &&
                   root_->model->frames > 1 &&
                   (is_flying_ || is_passive_ || state() == 6 || state() == 9)) {
            cycle_strip(root_->model->frames, dt);
        }

        for (std::size_t i = 0; i < brain_->sounds().size(); ++i) {
            ctx_->sound(brain_->sounds()[i],
                        position_ + retroeng::Vec3{0.0f, 40.0f, 0.0f},
                        brain_->sound_sources()[i]);
        }
    }

    if (is_passive_ || !player) {
        return;
    }

    const retroeng::Vec3 feet = *player;
    if (ctx_->ai() == RobotAi::Improved && !is_kamikaze()) {
        update_combat(dt, senses, feet);
    }

    if (ctx_->ai() == RobotAi::Classic) {
        if (mine_blows(feet)) {
            die();  // ObjHit with its hit points + 1 (0x13cfe0)
            return;
        }
    } else if (state() == 6 && is_kamikaze() && senses.see &&
        retroeng::distance(position_, feet + retroeng::Vec3{0.0f, 40.0f, 0.0f}) <=
            static_cast<float>(type_ != nullptr && type_->near
                                   ? *type_->near
                                   : 40) +
                kamikaze_reach) {
        detonate();
        return;
    }

    if ((state() == 7 || state() == 6 || state() == 9 || state() == 13) &&
        !is_stationary_) {
        move(dt, senses, feet);
        arm(feet);
    }

    update_transforms();
    for (EnemyPart* seg : turrets_) {
        if (!seg->gone) {
            aim(*seg, dt, seg == root_.get() ? senses.see : looks(*seg, feet),
                feet);
        }
    }

    for (EnemyPart* m : machines_) {
        if (!m->gone) {
            tick_machine(*m, dt, senses, feet);
        }
    }

    drop_bomb(feet);

    const formats::AisFire* fire = root_->fire();
    if (fire == nullptr || root_->is_turret()) {
        return;
    }

    // A walker or hover fires in a firing pose (frame flags 0x100: 0x13c899,
    // 0x1377ad); a hover without a script keeps its table's flags (dw26:
    // drone, scout 0x101).
    bool gate = true;
    const bool scripted = brain_ != nullptr && brain_->has_script();
    if ((state() == 7 || state() == 6) && scripted) {
        gate = brain_->firing_pose();
    } else if (state() == 6) {
        gate = type_ != nullptr && type_->params.size() > hover_flags &&
               (type_->params[hover_flags] & formats::AisAnimBlock::firing_pose) != 0;
    }

    if (gate) {
        try_fire(*root_, *fire, dt, feet);
    }
}

void Enemy::cycle_strip(int frames, float dt) {
    strip_t_ += dt;
    while (strip_t_ >= 1.0f / strip_fps) {
        strip_t_ -= 1.0f / strip_fps;
        root_->frame = (root_->frame + 1) % frames;
    }
}

int Enemy::dos_angle(const retroeng::Vec3& dir) {
    if (dir.x * dir.x + dir.z * dir.z < 1.0f) {
        return 0;
    }

    return round_to_int(std::atan2(-dir.x, -dir.z) / tau * 2048.0f) & 0x7FF;
}

AisSenses Enemy::sense(const std::optional<retroeng::Vec3>& player) {
    if (ctx_->frame_due()) {
        sense_count_ = sense_count_ == 0 ? 3 : sense_count_ - 1;
    }

    AisSenses result;
    result.blocked = blocked_;
    if (!player) {
        result.see = false;
        result.distance = 1e9f;
        result.bearing = 0;
        result.angle = 0;
        return result;
    }

    const retroeng::Vec3 to = *player - position_;
    const retroeng::Vec3 flat{to.x, 0.0f, to.z};
    const int angle = dos_angle(flat);
    const int facing = round_to_int(yaw_ / tau * 2048.0f) & 0x7FF;
    if (keeps_sight(*player)) {
        result.see = perceived_;
    } else {
        result.see = state() == 2 && !in_engage_range(*player)
                         ? false
                         : perceive(*player);
    }
    // The script's Distance is exact and 3D to his eye (0x12abe9 -> 0x13bf00
    // -> 0x14d775). IMPROVED too: the gun's range is 3D, so a flat one
    // stopped a walker on a hill above him out of range for good.
    const bool classic = ctx_->ai() == RobotAi::Classic;
    result.distance = retroeng::distance(eye_of(*player), position_);
    result.bearing = (angle - facing) & 0x7FF;
    if (classic) {
        result.bearing = bearing_3d(eye_of(*player), result.bearing);
    }
    result.angle = angle;
    return result;
}

// CLASSIC Bearing (0x12abfd): the angle between the 3D way to his eye and the
// facing (acos 0x14e8f3, 0..1024), on the side the flat bearing gives
// (0x13c1f4: 2048 - it to the right).
int Enemy::bearing_3d(const retroeng::Vec3& eye, int flat_bearing) const {
    const retroeng::Vec3 to = eye - position_;
    const float len = to.length();
    if (len < 1.0f) {
        return flat_bearing;
    }

    const float cos = std::clamp(retroeng::dot(to / len, forward()), -1.0f, 1.0f);
    const int off = round_to_int(std::acos(cos) / pi * 1024.0f);
    return flat_bearing > 1024 ? (2048 - off) & 0x7FF : off;
}

bool Enemy::perceive(const retroeng::Vec3& p) {
    if (!look_due(sense_count_)) {
        return perceived_;
    }

    if (alert_) {
        alert_ = false;
        perceived_ = true;
        return true;
    }

    perceived_ = dos_distance(p - position_) <= perception_range &&
                 in_cone(p) && line_of_sight(p);
    return perceived_;
}

// A CLASSIC walker or hover within dw6 of his eye skips the sight test
// (0x13c62b, 0x137576): seen and alert bits keep their last values.
bool Enemy::keeps_sight(const retroeng::Vec3& feet) const {
    if (ctx_->ai() != RobotAi::Classic || (state() != 7 && state() != 6) ||
        type_ == nullptr || !type_->near) {
        return false;
    }

    return retroeng::distance(eye_of(feet), position_) <=
           static_cast<float>(*type_->near);
}

ScriptClock Enemy::clock() const {
    if (ctx_->ai() != RobotAi::Classic) {
        return ScriptClock::Fixed;
    }
    return ctx_->frame_due() ? ScriptClock::DosFrame : ScriptClock::NoFrame;
}

bool Enemy::look_due(int count) const {
    return count == 0 && ctx_->frame_due();
}

bool Enemy::in_engage_range(const retroeng::Vec3& feet) {
    return in_range(*root_, feet);
}

bool Enemy::in_range(const EnemyPart& seg, const retroeng::Vec3& feet) const {
    const float range = seg.type != nullptr && seg.type->range
                            ? static_cast<float>(*seg.type->range)
                            : 800.0f;
    return retroeng::distance(eye_of(feet), seg.world.translation()) <= range;
}

retroeng::Vec3 Enemy::eye_of(const retroeng::Vec3& feet) const {
    return feet + retroeng::Vec3{0.0f, ctx_->player_eye(), 0.0f};
}

bool Enemy::gun_sight(const EnemyPart& seg, const retroeng::Vec3& feet) {
    const retroeng::Vec3 from =
        seg.world.translation() + retroeng::Vec3{0.0f, segment_eye, 0.0f};
    const retroeng::Vec3 to = eye_of(feet) - from;
    const float d = to.length();
    retroeng::physics::Hit hit;
    return d < 1.0f || !ctx_->world().raycast(from, to / d, d - 1.0f, hit);
}

bool Enemy::looks(EnemyPart& seg, const retroeng::Vec3& feet) {
    // FUN_00137965 -> 0x13c4da on the segment's own actor: beyond its engage
    // range its alert waits.
    if (!in_range(seg, feet)) {
        return false;
    }

    if (!look_due(seg.sense_count)) {
        return seg.perceived;
    }

    if (seg.alerted) {
        seg.alerted = false;
        seg.perceived = true;
        return true;
    }

    seg.perceived = dos_distance(eye_of(feet) - seg.world.translation()) <=
                        perception_range &&
                    gun_sight(seg, feet);
    return seg.perceived;
}

float Enemy::dos_distance(const retroeng::Vec3& d) {
    const float x = std::fabs(d.x);
    const float y = std::fabs(d.y);
    const float z = std::fabs(d.z);
    const float largest = std::max(x, std::max(y, z));
    return largest + (x + y + z - largest) / 4.0f;
}

bool Enemy::line_of_sight(const retroeng::Vec3& player_feet) {
    // A hung gun's eye is under it. A turret looks from 0xF over its record
    // too (0x13c4da): from a soldier's eye over it, MAP.283's cannons hung
    // under a ledge looked through the ledge and never fired (#89).
    // A CLASSIC walker looks from 0xF over its origin at his eye (0x13c64e
    // undoes the eye offset it added).
    const bool hover = state() == 6;
    const bool walker = state() == 7 && ctx_->ai() == RobotAi::Classic;
    const bool low_eye = hover || walker || state() == 2;
    const retroeng::Vec3 from =
        position_ + root_tilt_.transform_direction(retroeng::Vec3{
                        0.0f, low_eye ? segment_eye : eye_height, 0.0f});
    const retroeng::Vec3 target =
        walker ? eye_of(player_feet)
               : player_feet + retroeng::Vec3{
                                   0.0f, hover ? hover_look : aim_height, 0.0f};
    const retroeng::Vec3 to = target - from;
    const float d = to.length();
    retroeng::physics::Hit hit;
    return d < 1.0f || !ctx_->world().raycast(from, to / d, d - 1.0f, hit);
}

// ------------------------------------------------------------------ movement

void Enemy::move(float dt, const AisSenses& senses,
                 const retroeng::Vec3& player) {
    if (ctx_->ai() == RobotAi::Improved) {
        move_improved(dt, senses, player);
        return;
    }

    const bool see = senses.see;
    if (state() == 6) {
        move_hover(dt, see, player);
        return;
    }

    if (state() == 9) {
        move_hk(dt, player);
        return;
    }

    // DOS never roams (#57): a tank goes by its script alone (0x13d100), a
    // walker by its trail point (0x13c600).
    retroeng::Vec3 target = player;
    WalkerGait walk = WalkerGait::Follow;
    if (state() == 7) {
        walk = walker_goal(see, player, target);
    }

    retroeng::Vec3 to = target - position_;
    to.y = 0.0f;
    const float dist = to.length();
    float speed = move_speed_;
    float want_yaw =
        dist > 1.0f ? std::atan2(-to.x, -to.z) : yaw_;
    if (state() == 13) {
        want_yaw = brain_ != nullptr && brain_->has_var(44)
                       ? static_cast<float>(brain_->var(44, 0)) / 2048.0f * tau
                       : yaw_;
        if (brain_ != nullptr) {
            speed = static_cast<float>(brain_->var(
                48, type_ != nullptr && type_->speed ? *type_->speed : 0));
        }
    }

    yaw_ = wrap(approach(yaw_, want_yaw, turn_rate_ * dt));
    bool moving = true;
    if (state() == 7 && brain_ != nullptr) {
        moving = (brain_->looping() ||
                  (brain_->one_shot_walker() && brain_->firing_pose() &&
                   (brain_->anim_flags() & AisBrain::anim_done) == 0)) &&
                 !brain_->freeze_anim();
    }

    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 100.0f;
    if (state() == 13 && speed < 0.0f) {
        moving = true;
    } else if (state() == 7) {
        // Its near test is to the soldier (0x13c62b).
        moving = moving && walk == WalkerGait::Follow;
    } else if (dist <= near) {
        moving = false;
    }

    blocked_ = false;
    if (moving && std::fabs(speed) > 0.5f) {
        const retroeng::Vec3 fwd = mine_way(see, to);
        const retroeng::Vec3 step = fwd * speed * dt;
        const bool ground_bound = !is_flying_;
        const bool wall = path_blocked(step);
        if (state() == 7 && wall && walker_slide(step)) {
            trail_moved(WalkerStep::Slid);
        } else if (wall ||
                   (ground_bound && (too_steep(fwd) || drop_ahead(fwd) ||
                                     !floor_at(position_ + step)))) {
            blocked_ = true;
            if (state() == 7) {
                trail_blocked();
            }
        } else {
            position_ += step;
            if (state() == 7) {
                trail_moved(WalkerStep::Free);
            }
        }
    }

    if (is_flying_ && !(state() == 6 && is_kamikaze() && see)) {
        position_.y += std::clamp(hover_need(), -flyer_sink_speed * dt,
                                  flyer_climb_speed * dt);
    } else if (!is_flying_) {
        snap_to_ground(false);
    }
}

// CLASSIC walker (state 7, v1.01 0x13c600): where it heads and whether it
// steps.
//   within dw6 of him (0x13c62b) -> newest trail point held (0x13c7f9),
//                                   stand, face him
//   no point held, unseen (0x13c663) -> stand, face him (0x13c810)
//   no point held, seen -> take the newest (0x13b7b6; none: stand, face him)
//   point held -> walk at it, no sight test; within 25 the next (0x13b817)
Enemy::WalkerGait Enemy::walker_goal(bool see, const retroeng::Vec3& player,
                                     retroeng::Vec3& target) {
    const PlayerTrail& trail = ctx_->trail();
    target = player;
    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 0.0f;
    const retroeng::Vec3 eye = eye_of(player);
    if (retroeng::distance(eye, position_) <= near) {
        if (trail.ready() && trail.head() != 0) {
            node_ = trail.head();
            node_stamp_ = trail.stamp(trail.head());
        }

        return WalkerGait::Stand;
    }

    if (node_ == 0) {
        if (!see) {
            return WalkerGait::Stand;
        }

        // 0x13c685: DOS turns to a stale register; the port to him.
        if (!trail.ready() || trail.head() == 0) {
            return WalkerGait::Stand;
        }

        node_ = trail.head();
        node_stamp_ = trail.stamp(trail.head());
    }

    // 3D from its origin to the point lifted by dw5's |y| (0x13c69b).
    const float lift = type_ != nullptr && type_->shape_height
                           ? std::fabs(static_cast<float>(*type_->shape_height))
                           : 0.0f;
    const retroeng::Vec3 way =
        trail.at(node_) + retroeng::Vec3{0.0f, lift, 0.0f} - position_;
    if (way.length() <= walker_reach) {
        const int next = trail.ahead(node_, node_stamp_, 1);
        if (next >= 0) {
            node_ = next;
        }
    }

    node_stamp_ = trail.stamp(node_);  // 0x13c826
    target = trail.at(node_);
    return WalkerGait::Follow;
}

// A CLASSIC walker standing this tick (walker_goal's Stand: near him, or
// unseen with no trail point) holds its frame: 0x13c810 skips the anim step
// (0x137d8b) and the frame sounds (0x137db1). An ambush neither walks on the
// spot nor is heard (#100).
AnimStep Enemy::anim_step(bool see,
                          const std::optional<retroeng::Vec3>& player) const {
    if (ctx_->ai() != RobotAi::Classic || state() != 7 || !player) {
        return AnimStep::Run;
    }

    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 0.0f;
    const retroeng::Vec3 eye = eye_of(*player);
    if (retroeng::distance(eye, position_) <= near) {
        return AnimStep::Hold;
    }

    if (node_ != 0) {
        return AnimStep::Run;
    }

    const PlayerTrail& trail = ctx_->trail();
    return see && trail.ready() && trail.head() != 0 ? AnimStep::Run
                                                      : AnimStep::Hold;
}

// A blocked walker (0x13c766): none held, the newest; else 3 points back
// (0x13b7d8), none: it lets go.
void Enemy::trail_blocked() {
    const PlayerTrail& trail = ctx_->trail();
    node_ = node_ == 0 ? trail.head()
                       : std::max(trail.back(node_, node_stamp_, 3), 0);
    node_stamp_ = node_ != 0 ? trail.stamp(node_) : 0;
}

// A walker's step moves its trail point (the move codes of 0x13b35e,
// 0x13c7ac): free (4) the point 2 newer, so it cuts across his way (0x13c7df);
// slid along a wall (5) the one older (0x13c7c5).
void Enemy::trail_moved(WalkerStep how) {
    if (node_ == 0) {
        return;
    }

    const PlayerTrail& trail = ctx_->trail();
    const int next = how == WalkerStep::Free
                         ? trail.ahead(node_, node_stamp_, free_ahead)
                         : trail.back(node_, node_stamp_, slid_back);
    if (next >= 0) {
        node_ = next;
        node_stamp_ = trail.stamp(next);
    }
}

// A walker that meets a wall turns its step along it at the same length, as
// 0x13b35e turns the hover's (0x13b4a2), and rounds the corner. False when
// the turned step is blocked too or has no floor.
bool Enemy::walker_slide(const retroeng::Vec3& step) {
    const retroeng::Vec3 from = position_ + retroeng::Vec3{0.0f, 60.0f, 0.0f};
    const float len = step.length();
    retroeng::physics::Hit hit;
    if (len < 1e-4f || !cast(from, from + step / len * (len + 40.0f), hit)) {
        return false;
    }

    retroeng::Vec3 normal = hit.normal;
    normal.y = 0.0f;
    if (normal.length() < 1e-3f) {
        return false;
    }

    normal = retroeng::normalize(normal);
    retroeng::Vec3 along = step - normal * retroeng::dot(step, normal);
    if (along.length() < min_slide) {
        return false;
    }

    along = retroeng::normalize(along) * len;
    const retroeng::Vec3 fwd = retroeng::normalize(along);
    if (path_blocked(along) || too_steep(fwd) || drop_ahead(fwd) ||
        !floor_at(position_ + along)) {
        return false;
    }

    position_ += along;
    return true;
}

bool Enemy::cast(const retroeng::Vec3& from, const retroeng::Vec3& to,
                 retroeng::physics::Hit& hit) {
    const retroeng::Vec3 d = to - from;
    const float len = d.length();
    return len > 1e-3f && ctx_->world().raycast(from, d / len, len, hit);
}

float Enemy::surface_at(const retroeng::Vec3& at) {
    const retroeng::Vec3 from = at + retroeng::Vec3{0.0f, surface_up, 0.0f};
    const retroeng::Vec3 ray =
        at - retroeng::Vec3{0.0f, surface_down, 0.0f} - from;
    const float len = ray.length();
    retroeng::Vec3 dir = ray / len;
    dir = dir / dir.length();

    // The engine's ray gathers the column again every 512 units (51 times
    // for these 26 000): gather it once and take the nearest crossing as that
    // ray computes it (same answer, bit for bit).
    column_.clear();
    ctx_->world().gather(
        retroeng::physics::Box{retroeng::min(from, from + ray),
                               retroeng::max(from, from + ray)}
            .grow(1.0f),
        column_);
    float best = std::numeric_limits<float>::max();
    for (const retroeng::physics::Triangle& tri : column_) {
        float d = 0.0f;
        if (retroeng::physics::intersect::ray(from, dir, tri, d) && d <= len &&
            d < best) {
            best = d;
        }
    }

    return best <= len ? (from + dir * best).y : at.y;
}

float Enemy::hover_need() {
    // Under open sky: up to flyer_min_alt over the highest surface (roofs)
    // under it and ahead. Under a ceiling: over the floor, ceiling_gap under
    // the ceiling (negative: sink away from it); the roof had lifted it into
    // the ceiling and out of sight for good (#23).
    const retroeng::Vec3 ahead = position_ + forward() * flyer_lookahead;
    const retroeng::Vec3 up{0.0f, 1.0f, 0.0f};
    retroeng::physics::Hit roof;
    if (!cast(position_ + up, position_ + up * (flyer_min_alt + ceiling_gap),
              roof)) {
        return std::max(std::max(surface_at(position_), surface_at(ahead)) +
                            flyer_min_alt - position_.y,
                        0.0f);
    }

    const float floor = std::max(floor_under(position_), floor_under(ahead));
    const float climb = std::max(floor + flyer_min_alt - position_.y, 0.0f);
    return std::min(climb, roof.point.y - ceiling_gap - position_.y);
}

retroeng::Vec3 Enemy::mine_way(bool see, const retroeng::Vec3& to) {
    // A flying mine in sight goes straight the soldier's way, as DOS moves a
    // hover (0x137545; its turn is only its look). Steered by its turn rate
    // it circled him once it overshot (#23).
    const retroeng::Vec3 flat_to{to.x, 0.0f, to.z};
    if (!homes(see) || flat_to.length_squared() < 1.0f) {
        return forward();
    }

    return retroeng::normalize(flat_to);
}

bool Enemy::homes(bool see) {
    return see && state() == 6 && is_flying_ && is_kamikaze();
}

float Enemy::floor_under(const retroeng::Vec3& at) {
    retroeng::physics::Hit hit;
    return cast(at + retroeng::Vec3{0.0f, 1.0f, 0.0f},
                at - retroeng::Vec3{0.0f, surface_down, 0.0f}, hit)
               ? hit.point.y
               : -std::numeric_limits<float>::infinity();
}

// CLASSIC hover (state 6, v1.01 0x137545). More than dw6 from the soldier's
// eye (0x137576) it flies straight, in 3D, dw4 u/s, at its point on his trail
// (PlayerTrail), lifted by its shape's height: none held, it takes the newest
// once it perceives him, else stands. Within 15 of the point it takes the
// next (0x13b817) and flies at that one's own place. A free step takes the
// point 2 newer (0x137720), a step slid along a wall the one before
// (0x137706); blocked, it backs 3 (0x13b7d8; none: it lets go). Outdoors dw10
// caps its height over the
// ground (0x137683). It always turns to face him (dw7). No ground test.
// Not ported: the terrain's partial steps (0x13b35e's 3..1: it slides there
// too); when no next point exists DOS flies at a stale register, the port
// keeps its point.
void Enemy::move_hover(float dt, bool see, const retroeng::Vec3& player) {
    const retroeng::Vec3 eye = eye_of(player);
    const retroeng::Vec3 to = eye - position_;
    yaw_ = wrap(approach(yaw_, std::atan2(-to.x, -to.z), turn_rate_ * dt));
    blocked_ = false;
    const float near = type_ != nullptr && type_->near
                           ? static_cast<float>(*type_->near)
                           : 0.0f;
    if (to.length() > near && !step_hover(dt, see)) {
        return;
    }

    // 0x137738: what its point holds now.
    node_stamp_ = node_ != 0 ? ctx_->trail().stamp(node_) : 0;
}

// CLASSIC HK (state 9, v1.01 0x13cb00). It never steers straight at him:
//   on along its facing at its speed now (0x138868)
//   yaw += rate; rate += dw6 toward his bearing, capped at dw5, never braked:
//     it overshoots and comes round again, circling and passing over him
//   vertical: 250 toward his eye (0xd49b8); outdoors under dw7 - 100 over
//     the ground 300 up (0x14575d); else the level in dw9's reach
//     (0x13a95d/0x13ad2e): over 100 deep 300 up, over -50 hold; the climb
//     reaches it at dw8
//   speed reaches the script's var 56 at dw4; climbing caps var 56 to 400
// The ground check runs outdoors only ([0x54c96] == 1). Deviations: it
// counts the level under it; the reach is probed along its way, not as a
// sphere round it; it never goes through a wall (DOS just moves it,
// 0x13c5c0); no bank (0x13cdea).
void Enemy::move_hk(float dt, const retroeng::Vec3& player) {
    const auto param = [this](std::size_t i) {
        return type_ != nullptr && type_->params.size() > i
                   ? static_cast<float>(type_->params[i])
                   : 0.0f;
    };
    constexpr float dos_angle_rad = tau / 2048.0f;

    blocked_ = false;
    const retroeng::Vec3 step = forward() * (hk_speed_ * dt);
    if (path_blocked(step)) {
        blocked_ = true;
    } else {
        position_ += step;
    }

    // The turn: last tick's rate, then the rate gains toward his bearing.
    const retroeng::Vec3 to = player - position_;
    const float bearing = wrap(std::atan2(-to.x, -to.z) - yaw_);
    yaw_ = wrap(yaw_ + hk_turn_ * dt);
    const float cap = param(hk_turn_max) * dos_angle_rad;
    const float gain = param(hk_turn_accel) * dos_angle_rad * dt;
    hk_turn_ = std::clamp(hk_turn_ + (bearing < 0.0f ? -gain : gain), -cap, cap);

    float want = eye_of(player).y > position_.y ? hk_sink : -hk_sink;
    const float height = position_.y - surface_at(position_);
    const std::optional<float> overlap = hk_overlap(param(hk_avoid));
    if (ctx_->outdoor() && param(hk_floor) - height > hk_floor_margin) {
        want = hk_climb;
    } else if (overlap && *overlap > hk_overlap_climb) {
        want = hk_climb;
    } else if (overlap && *overlap > hk_overlap_hold) {
        want = 0.0f;
    }

    const float climb_step = param(hk_climb_accel) * dt;
    hk_climb_ += std::clamp(want - hk_climb_, -climb_step, climb_step);
    position_.y += hk_climb_ * dt;

    // Climbing, the cap is written into var 56 itself (0x13cd2d): it holds
    // till the script's next SET 56.
    if (hk_climb_ != 0.0f && brain_ != nullptr && brain_->has_var(hk_speed_var)) {
        const int cap = static_cast<int>(hk_climbing_speed);
        brain_->set_var(hk_speed_var,
                        std::clamp(brain_->var(hk_speed_var, 0), -cap, cap));
    }
    const float target = brain_ != nullptr
                             ? static_cast<float>(brain_->var(hk_speed_var, 0))
                             : 0.0f;

    const float speed_step = param(hk_accel) * dt;
    hk_speed_ += std::clamp(target - hk_speed_, -speed_step, speed_step);
}

std::optional<float> Enemy::hk_overlap(float reach) {
    if (reach <= 0.0f) {
        return std::nullopt;
    }

    // Along its way (backward when it backs off), at its origin and its
    // belly.
    const retroeng::Vec3 way = forward() * (hk_speed_ < 0.0f ? -1.0f : 1.0f);
    std::optional<float> deepest;
    for (const float drop : {0.0f, hk_belly}) {
        const retroeng::Vec3 from =
            position_ - retroeng::Vec3{0.0f, drop, 0.0f};
        retroeng::physics::Hit hit;
        if (!cast(from, from + way * reach, hit)) {
            continue;
        }

        const float depth = reach - retroeng::distance(from, hit.point);
        deepest = std::max(deepest.value_or(depth), depth);
    }
    return deepest;
}

bool Enemy::step_hover(float dt, bool see) {
    const PlayerTrail& trail = ctx_->trail();
    if (node_ == 0) {
        if (!see || !trail.ready() || trail.head() == 0) {
            return false;
        }

        node_ = trail.head();
        node_stamp_ = trail.stamp(trail.head());
    }

    const float lift = type_ != nullptr && type_->shape_height
                           ? static_cast<float>(*type_->shape_height)
                           : 0.0f;
    retroeng::Vec3 target = trail.at(node_) + retroeng::Vec3{0.0f, lift, 0.0f};
    if (retroeng::distance(target, position_) <= trail_reach) {
        const int next = trail.ahead(node_, node_stamp_, 1);
        if (next >= 0) {
            node_ = next;
            target = trail.at(next);
        }
    }

    const retroeng::Vec3 way = target - position_;
    const retroeng::Vec3 step = way.length_squared() > 1e-6f
                                    ? retroeng::normalize(way) * (move_speed_ * dt)
                                    : retroeng::Vec3::zero();
    const HoverStep result = slide_hover(step);
    if (result == HoverStep::Blocked) {
        blocked_ = true;
        node_ = node_ == 0
                    ? trail.head()
                    : std::max(trail.back(node_, node_stamp_, blocked_back), 0);
        node_stamp_ = trail.stamp(node_);
        return true;
    }

    const int node = result == HoverStep::Free
                         ? trail.ahead(node_, node_stamp_, free_ahead)
                         : trail.back(node_, node_stamp_, slid_back);
    if (node >= 0) {
        node_ = node;
    }

    if (ctx_->outdoor() && type_ != nullptr &&
        type_->params.size() > hover_ceiling &&
        type_->params[hover_ceiling] > 0) {
        position_.y = std::min(
            position_.y, surface_at(position_) +
                             static_cast<float>(type_->params[hover_ceiling]));
    }

    return true;
}

// 0x13b35e: the hover's balls at the step's end; met, the step turned along
// the surface at the same length (0x13b4a2), once. One already in the level
// may move on that is no deeper (a marker set on the floor).
Enemy::HoverStep Enemy::slide_hover(const retroeng::Vec3& step) {
    const retroeng::Vec3 none = retroeng::Vec3::zero();
    const auto push = [this](const retroeng::Vec3& by) {
        return collision::finite_push(ctx_->world(), hover_balls(),
                                      position_ + by, 0.0f, 1);
    };
    const float depth = push(none).length();
    const auto met = [&push, &none, depth](const retroeng::Vec3& by) {
        const retroeng::Vec3 out = push(by);
        return out.length() > depth ? out : none;
    };
    const auto crosses = [this, depth](const retroeng::Vec3& by) {
        retroeng::physics::Hit hit;
        return depth == 0.0f && cast(position_, position_ + by, hit);
    };

    const retroeng::Vec3 contact = met(step);
    if (contact == none) {
        if (crosses(step)) {
            return HoverStep::Blocked;
        }

        position_ += step;
        return HoverStep::Free;
    }

    const retroeng::Vec3 normal = retroeng::normalize(contact);
    retroeng::Vec3 along = step - normal * retroeng::dot(step, normal);
    if (along.length() < min_slide) {
        return HoverStep::Blocked;
    }

    along = retroeng::normalize(along) * step.length();
    if (met(along) != none || crosses(along)) {
        return HoverStep::Blocked;
    }

    position_ += along;
    return HoverStep::Slid;
}

const retroeng::physics::SphereBody& Enemy::hover_balls() {
    if (hover_balls_) {
        return *hover_balls_;
    }

    const std::string name = type_ != nullptr ? lower(type_->name) : "";
    if (name == "flencer") {
        hover_balls_.emplace(flencer_radius, std::vector<retroeng::Vec3>{
                                                 {0.0f, flencer_ball, 0.0f},
                                                 {0.0f, -flencer_ball, 0.0f}});
    } else if (name == "hvrtnk") {
        hover_balls_.emplace(ball_radius, std::vector<retroeng::Vec3>{
                                              {0.0f, tank_ball, 0.0f},
                                              {0.0f, 0.0f, 0.0f},
                                              {0.0f, -tank_ball, 0.0f}});
    } else {
        hover_balls_.emplace(name == "scout" ? scout_radius : ball_radius);
    }

    return *hover_balls_;
}

// Motion kind 3 (0x13cf8d): within dw30 of his eye a mine sounds dw31 once and
// alerts itself.
void Enemy::arm(const retroeng::Vec3& feet) {
    if (armed_ || state() != 6 || type_ == nullptr ||
        type_->params.size() <= arm_sound ||
        type_->params[motion_kind] != mine_kind ||
        type_->params[arm_sound] == 0) {
        return;
    }

    const retroeng::Vec3 eye = eye_of(feet);
    if (retroeng::distance(eye, position_) >
        static_cast<float>(type_->params[arm_range])) {
        return;
    }

    armed_ = true;
    alert_ = true;
    ctx_->sound(type_->params[arm_sound], position_, AisSoundSource::Script);
}

// Motion kind 3 (0x13cf8d), every frame: sounds and alerts within dw30 (arm),
// then within dw29 of his eye it blows. No sight test, no gun check.
bool Enemy::mine_blows(const retroeng::Vec3& feet) {
    if (state() != 6 || type_ == nullptr ||
        type_->params.size() <= arm_sound ||
        type_->params[motion_kind] != mine_kind) {
        return false;
    }

    arm(feet);
    return retroeng::distance(eye_of(feet), position_) <=
           static_cast<float>(type_->params[mine_reach]);
}

bool Enemy::path_blocked(const retroeng::Vec3& step) {
    const retroeng::Vec3 from =
        position_ + retroeng::Vec3{0.0f, 60.0f, 0.0f};
    const float len = step.length();
    retroeng::physics::Hit hit;
    return len > 1e-4f &&
           cast(from, from + step / len * (len + 40.0f), hit);
}

retroeng::Mat4 Enemy::drawn_root(float alpha) const {
    if (alpha >= 1.0f) {
        return root().world;
    }

    const retroeng::Vec3 at =
        interpolation::lerp(previous_position_, position_, alpha);
    const float yaw =
        at == position_
            ? yaw_
            : interpolation::lerp_angle(previous_yaw_, yaw_, alpha);
    const retroeng::Vec3 bob{
        0.0f, previous_bob_ + (bob_ - previous_bob_) * alpha, 0.0f};
    return retroeng::Mat4::create_rotation_y(yaw) * root_tilt_ *
           retroeng::Mat4::create_translation(at + bob);
}

retroeng::Mat4 Enemy::tilt(const formats::EnemyType* type) {
    // Params 1 and 3: 0x129a9d copies params 1-3 to the actor's pitch, yaw,
    // roll, turned after the yaw as FUN_0014e100 does. The hung guns (h < 0:
    // smltrrt 8/10/12/29, hvytrrt2 21, hvytrrt 22-24) carry roll 1024.
    if (type == nullptr || type->params.size() <= 3) {
        return retroeng::Mat4::identity();
    }

    return retroeng::Mat4::create_rotation_x(static_cast<float>(
               formats::MapFile::angle_radians(type->params[1]))) *
           retroeng::Mat4::create_rotation_z(-static_cast<float>(
               formats::MapFile::angle_radians(type->params[3])));
}

void Enemy::bob(float dt) {
    // A hover's motion kind (dw27) runs after its move (v1.01 0x137797:
    // 0x13cf00, table 0x5c8fc). Kind 1, the bob (0x13cf19): phase += dw28*dt
    // (2048 a turn), then y += sin(phase)*dw29 every frame, DOS Y down.
    // Summed over bob_fps frames a second that sinks the drone 0..2*dw29*fps/w
    // under its place: 45 every 2 s.
    if (state() != 6 || type_ == nullptr || type_->params.size() <= bob_step ||
        type_->params[motion_kind] != bob_kind ||
        type_->params[bob_rate] == 0) {
        return;
    }

    const float w = static_cast<float>(type_->params[bob_rate]) / 2048.0f * tau;
    bob_phase_ = std::fmod(bob_phase_ + w * dt, tau);
    bob_ = -static_cast<float>(type_->params[bob_step]) * bob_fps *
           (1.0f - std::cos(bob_phase_)) / w;
}

bool Enemy::drop_ahead(const retroeng::Vec3& fwd) {
    const retroeng::Vec3 ahead = position_ + fwd * drop_look_;
    const float max_drop =
        terminator() ? max_drop_terminator : max_drop_other;
    retroeng::physics::Hit hit;
    return !cast(ahead + retroeng::Vec3{0.0f, 60.0f, 0.0f},
                 ahead + retroeng::Vec3{0.0f, foot_offset_ - max_drop - 60.0f,
                                        0.0f},
                 hit);
}

bool Enemy::floor_at(const retroeng::Vec3& at) {
    // DOS takes no step without a floor near the feet there (0x13b630:
    // 0x1E over to 0x1E under); here the window snap_to_ground follows.
    // drop_look_ ahead alone let a T-800 off a catwalk 146 high, to walk on
    // at its height over the soldier (#87).
    const float feet_y = position_.y + foot_offset_;
    const float up = terminator() ? step_terminator : step_other;
    const float down =
        terminator() ? max_drop_terminator : max_drop_other;
    retroeng::physics::Hit hit;
    return floor_ray(at, feet_y + up, feet_y - down, false, hit);
}

bool Enemy::too_steep(const retroeng::Vec3& fwd) {
    const float feet_y = position_.y + foot_offset_;
    const float step = terminator() ? step_terminator : step_other;
    const retroeng::Vec3 near = position_ + fwd * 40.0f;
    const float top = feet_y + step + 1.0f;
    retroeng::physics::Hit hit;
    if (cast(retroeng::Vec3{position_.x, top, position_.z},
             retroeng::Vec3{near.x, top, near.z}, hit)) {
        return true;
    }

    if (cast(retroeng::Vec3{near.x, top, near.z},
             retroeng::Vec3{near.x, feet_y - 400.0f, near.z}, hit) &&
        hit.point.y - feet_y > step) {
        return true;
    }

    const float limit =
        terminator() ? slope_terminator : slope_other;
    const float max_rise = 120.0f * std::tan(limit);
    const retroeng::Vec3 ahead = position_ + fwd * 120.0f;
    if (!cast(retroeng::Vec3{ahead.x, feet_y + max_rise + 1.0f, ahead.z},
              retroeng::Vec3{ahead.x, feet_y - 400.0f, ahead.z}, hit)) {
        return false;
    }

    const float rise = hit.point.y - feet_y;
    return rise > 0.0f && std::atan2(rise, 120.0f) > limit;
}

bool Enemy::snap_to_ground(bool init) {
    const float feet_y = position_.y + foot_offset_;
    const float up = init ? 60.0f
                          : (terminator() ? step_terminator : step_other);
    const float down =
        init ? 400.0f
             : (terminator() ? max_drop_terminator : max_drop_other);
    retroeng::physics::Hit hit;
    bool found = floor_ray(position_, feet_y + up, feet_y - down, false, hit);
    if (!found && init) {
        for (float r : {40.0f, 80.0f}) {
            for (int i = 0; i < 8 && !found; ++i) {
                const float a = tau * static_cast<float>(i) / 8.0f;
                const retroeng::Vec3 off{std::cos(a) * r, 0.0f,
                                         std::sin(a) * r};
                if (floor_ray(position_ + off, feet_y + up, feet_y - down,
                              false, hit)) {
                    found = true;
                    position_ += off;
                }
            }

            if (found) {
                break;
            }
        }
    }

    if (!found) {
        retroeng::physics::Hit pop;
        if (floor_ray(position_, feet_y + (init ? 240.0f : sink_recover),
                      feet_y + up, true, pop)) {
            position_.y = pop.point.y - foot_offset_;
            return true;
        }

        if (init) {
            return true;
        }

        // No floor in a step's reach (a save from when walkers left
        // catwalks, #87): stand on the one under it, as at the start.
        return snap_to_ground(true);
    }

    position_.y = hit.point.y - foot_offset_;
    return true;
}

bool Enemy::floor_ray(const retroeng::Vec3& at, float top, float bottom,
                      bool floor_only, retroeng::physics::Hit& hit) {
    if (!cast(retroeng::Vec3{at.x, top, at.z},
              retroeng::Vec3{at.x, bottom, at.z}, hit)) {
        return false;
    }

    return !floor_only || hit.normal.y >= 0.5f;
}

// ------------------------------------------------------------------ turrets,
// machines, fire

void Enemy::aim(EnemyPart& segment, float dt, bool see,
                const retroeng::Vec3& player) {
    const formats::EnemyType* t = segment.type;
    const retroeng::Vec3 origin = segment.world.translation();
    bool engaged = false;
    retroeng::Vec3 to_target{turret_rest_x, turret_rest_y, turret_rest_z};
    if (see) {
        const retroeng::Vec3 to_player = eye_of(player) - origin;
        const float range = t != nullptr && t->range
                                ? static_cast<float>(*t->range)
                                : 800.0f;
        if (to_player.length() <= range) {
            to_target = to_player;
            engaged = true;
        }
    } else if (watches_shooter(segment)) {
        to_target = eye_of(player) - origin;
    }

    retroeng::Mat4 parent_world =
        segment.parent != nullptr
            ? segment.parent->world
            : retroeng::Mat4::create_rotation_y(yaw_);
    if (&segment == root_.get()) {
        // The yaw turns inside the tilt: a hung gun's is mirrored.
        parent_world = root_tilt_;
    }

    parent_world.m[12] = 0.0f;
    parent_world.m[13] = 0.0f;
    parent_world.m[14] = 0.0f;
    retroeng::Mat4 inv = retroeng::Mat4::identity();
    if (!parent_world.try_invert(inv)) {
        inv = retroeng::Mat4::zero();
    }

    const retroeng::Vec3 d = inv.transform_direction(to_target);
    const float rate =
        (t != nullptr && t->turn && *t->turn > 0 ? static_cast<float>(*t->turn)
                                                 : 512.0f) /
        2048.0f * tau * dt;
    const float amin = static_cast<float>(
                           t != nullptr && t->angle_min ? *t->angle_min : -2048) /
                       2048.0f * tau;
    const float amax = static_cast<float>(
                           t != nullptr && t->angle_max ? *t->angle_max : 2048) /
                       2048.0f * tau;
    if ((t != nullptr && t->axis ? *t->axis : 1) == 1) {
        const float want = std::atan2(-d.x, -d.z);
        const float rest = &segment == root_.get() ? root_rest_yaw_
                                                   : segment.rest_yaw;
        float rel = wrap(want - rest);
        if (amax - amin < tau - 0.01f) {
            rel = std::clamp(rel, amin, amax);
        }

        if (&segment == root_.get()) {
            yaw_ = wrap(approach(yaw_, rest + rel, rate));
        } else {
            segment.yaw = wrap(approach(segment.yaw, rest + rel, rate));
        }
    } else {
        // +X rotation raises the nose here. The gun swings amax away from its
        // mount, amin toward it (smltrrt: 480 up, 32 down; hung, the other
        // way round in the world): read inverted, a hung cannon stopped 5
        // degrees under the ceiling and never aimed at him (#89).
        float want = std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z));
        want = std::clamp(want, std::min(amin, amax), std::max(amin, amax));
        segment.pitch = approach(segment.pitch, want, rate);
    }

    update_transforms();
    if (!engaged) {
        return;
    }

    if (const formats::AisFire* fire = segment.fire()) {
        try_fire(segment, *fire, dt, player);
    }
}

void Enemy::tick_machine(EnemyPart& segment, float dt, const AisSenses& senses,
                         const retroeng::Vec3& player) {
    AisBrain& brain = *segment.brain;
    brain.update(dt, senses, AnimStep::Run, clock());
    if (brain.frame_changed()) {
        segment.frame = clamp_frame(segment, brain.frame());
    }

    for (std::size_t i = 0; i < brain.sounds().size(); ++i) {
        ctx_->sound(brain.sounds()[i], segment.world.translation(),
                    brain.sound_sources()[i]);
    }

    if (segment.model == nullptr || segment.model->tips.empty()) {
        return;
    }

    const int index = std::clamp(segment.frame, 0,
                                 static_cast<int>(segment.model->tips.size()) - 1);
    const retroeng::Vec3 tip = segment.world.transform_point(
        segment.model->tips[static_cast<std::size_t>(index)]);
    if (retroeng::distance(tip, player + retroeng::Vec3{0.0f, 40.0f, 0.0f}) <=
        machine_margin) {
        ctx_->hurt_player(machine_hit_damage, DamageKind::Melee, tip);
    }
}

// DOS fire (0x137d10), once a DOS frame: the soldier within range of the
// segment's origin and in its aim cosine (or within 140 and 45 degrees,
// 0x137d3a), a walker or hover only while it perceives him (its callers test
// 0x13c59e), then rand & 0x3ff under rate x the difficulty's fire factor
// (0x13c17a). The bolt leaves the muzzle (its X swapped each shot when the
// speed is negative) r*17/16 out along the line to the target (0x13c055) at
// |speed| u/s, no spread.
void Enemy::try_fire(EnemyPart& part, const formats::AisFire& fire, float dt,
                     const retroeng::Vec3& player) {
    (void)dt;
    if (ctx_->hold_fire() || !ctx_->frame_due()) {
        return;
    }

    // The target: the eye (0xd49b4); a walker's [0x8de9] / 2 under it (18
    // standing). CLASSIC follows his eye as it stands (crouched: 35, 8).
    const bool classic = ctx_->ai() == RobotAi::Classic;
    const float eye_y = classic ? ctx_->player_eye() : dos_eye;
    const float drop = classic
                           ? static_cast<float>((static_cast<int>(eye_y) >> 1) >> 1)
                           : walker_aim_drop;
    const float eye =
        state() == 7 && &part == root_.get() ? eye_y - drop : eye_y;
    const retroeng::Vec3 aim = player + retroeng::Vec3{0.0f, eye, 0.0f};
    const retroeng::Vec3 to = aim - part.world.translation();
    const float dist = to.length();
    if (dist > static_cast<float>(fire.range) || dist < 1.0f) {
        return;
    }

    const float cos = retroeng::dot(part.forward(), to / dist);
    const bool close = dist < close_range && cos > close_cos;
    if ((!close && cos < static_cast<float>(fire.aim_gate) / fixed1) ||
        (!part.is_turret() && !sees_)) {
        return;
    }

    const bool twin = fire.speed < 0;
    const float x = part.muzzle_swapped != twin
                        ? -static_cast<float>(fire.muzzle_x)
                        : static_cast<float>(fire.muzzle_x);
    // Improved: reacted, its turn (a token), its aim swung onto him.
    const bool improved = ctx_->ai() == RobotAi::Improved;
    if (improved && !ready(aim)) {
        return;
    }

    const retroeng::Vec3 muzzle = part.world.transform_point(
        retroeng::Vec3{x, static_cast<float>(-fire.muzzle_y),
                       static_cast<float>(-fire.muzzle_z)});
    if (improved && (aim - muzzle).length_squared() < 1e-6f) {
        return;  // the muzzle on the aim: no way to fire along
    }

    // Improved: no shot into a wall, turrets included (the eye's line and the
    // bolt's, from where it starts: the muzzle of a gun standing on the floor
    // is in it).
    const int r = rounded_radius(part.blast_pad());
    const retroeng::Vec3 start =
        muzzle + retroeng::normalize(aim - muzzle) * static_cast<float>(r + (r >> 4));
    if (improved && (hurts_robots(fire, aim) ||
                     !clear_shot(part, start, aim, player))) {
        return;
    }

    if (!fire_roll(fire.rate)) {
        return;
    }

    part.muzzle_swapped = part.muzzle_swapped != twin;
    const retroeng::Vec3 dir = retroeng::normalize(aim - muzzle);
    ++shots_fired_;
    token_shots_ += improved ? 1 : 0;
    ctx_->shoot(*this, fire.ammo,
                muzzle + dir * static_cast<float>(r + (r >> 4)), dir,
                std::fabs(static_cast<float>(fire.speed)));
}

bool Enemy::fire_roll(int rate) {
    const std::int64_t factor =
        static_cast<std::int64_t>(ctx_->difficulty().enemy_fire * fixed1);
    const int chance = static_cast<int>(
        (static_cast<std::int64_t>(rate) * factor + 0x8000) >> 16);
    return ctx_->rng().next(roll_range) < chance;
}

// The bomber's motion kind 4 (0x13cfe8), once a DOS frame: within dw27 of
// his eye (exact, 0x14d775), his height counted an eighth, a roll under dw28 lets ammo dw32 go
// dw30 under it (0x122f64), then sound 7. No sight test (#97).
void Enemy::drop_bomb(const retroeng::Vec3& feet) {
    if (state() != 9 || type_ == nullptr ||
        type_->params.size() <= bomb_ammo ||
        type_->params[hk_motion_kind] != bomb_kind || ctx_->hold_fire() ||
        !ctx_->frame_due()) {
        return;
    }

    retroeng::Vec3 to = eye_of(feet) - position_;
    to.y *= bomb_height_share;
    if (to.length() > static_cast<float>(type_->params[bomb_range]) ||
        !fire_roll(type_->params[bomb_rate])) {
        return;
    }

    const float drop = static_cast<float>(type_->params[bomb_drop]);
    ctx_->bomb(*this, type_->params[bomb_ammo],
               position_ - retroeng::Vec3{0.0f, drop, 0.0f});
    ctx_->sound(bomb_sound, position_, AisSoundSource::Script);
    ++shots_fired_;
}

bool Enemy::is_kamikaze() {
    if (kamikaze_ < 0) {
        bool armed = false;
        for (EnemyPart* p : root_->walk()) {
            if (p->fire() != nullptr) {
                armed = true;
                break;
            }
        }
        kamikaze_ = armed ? 0 : 1;
    }

    return kamikaze_ == 1;
}

// ------------------------------------------------------------------ damage and
// death

void Enemy::take_damage(const Damage& damage) {
    if (indestructible_ || !alive()) {
        return;
    }

    root_->hp -= std::max(damage.points, 0.0f);
    ctx_->hit_sound(position_ + retroeng::Vec3{0.0f, 40.0f, 0.0f});
    witness_hit();

    // FUN_00139819 (0x1398e6) sets the alert bit 0x8000 on the actor and its
    // children: the next perception test (Sense) counts as seen, and that
    // answer holds until the test after it.
    alert_ = true;
    for (const auto& child : root_->children) {
        alert(*child);
    }

    if (root_->hp <= 0.0f) {
        die();
    }
}

void Enemy::hit(EnemyPart& part, const Damage& damage) {
    if (&part == root_.get()) {
        take_damage(damage);
        return;
    }

    if (dead_ || hidden_ || part.gone || part.hp <= 0.0f) {
        return;
    }

    part.hp -= std::max(damage.points, 0.0f);
    ctx_->hit_sound(part.world.translation());
    witness_hit();
    alert(part);
    if (part.hp <= 0.0f) {
        ctx_->part_destroyed(*this, part);
    }
}

void Enemy::alert(EnemyPart& part) {
    for (EnemyPart* p : part.walk()) {
        p->alerted = true;
    }
}

void Enemy::fire_death_act() {
    if (death_act_ <= 0 || death_act_ >= 0xFE || (death_state_ & 4) == 0) {
        return;
    }

    const int act = death_act_;
    death_act_ = 0xFF;
    ctx_->raise_death_act(act, marker_offset_, *this);
}

void Enemy::die() {
    if (dead_) {
        return;
    }

    dead_ = true;
    fire_death_act();
    ctx_->destroyed(*this, false);
}

void Enemy::detonate() {
    if (dead_) {
        return;
    }

    dead_ = true;
    fire_death_act();
    ctx_->destroyed(*this, true);
}

int Enemy::death_blast_damage(float d, float pad) {
    // Out of reach (or NaN): no damage, and no float-to-int overflow below.
    const float reach = static_cast<float>(death_blast) + pad;
    if (!(d < reach)) {
        return 0;
    }

    const int k = static_cast<int>(
        std::floor((reach - d) * 256.0f / static_cast<float>(death_blast)));
    const int dmg = (k * death_blast) >> 8;
    return dmg >= death_blast_min ? dmg : 0;
}

float Enemy::walk_speed_of(const std::string& name) {
    static const std::map<std::string, float> speeds = {
        {"endoskel", 60.0f}, {"endorfl", 59.0f},  {"t600pst", 59.0f},
        {"t600rfl", 59.0f},  {"t800pst", 59.0f},  {"t800rfl", 59.0f},
        {"raptor", 74.0f},   {"spidbot", 57.0f},  {"t-rexleg", 74.0f}};
    const auto it = speeds.find(lower(name));
    return it != speeds.end() ? it->second : 0.0f;
}

}  // namespace skynet::enemies
