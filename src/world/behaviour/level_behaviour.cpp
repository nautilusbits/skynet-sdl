#include "world/behaviour/level_behaviour.h"

#include "core/game_zones.h"
#include "core/interpolation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/prof.h"
#include "formats/model3d.h"
#include "world/collision/level_collision.h"

namespace skynet::behaviour {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;
using retroeng::Mat4;
using retroeng::StateHash;
using retroeng::Vec3;

namespace {

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

}  // namespace

LevelBehaviour::LevelBehaviour(const MapFile& map,
                               const formats::TransfrmPrs& transfrm,
                               MissionProgress& mission,
                               BehaviourListener* listener, int seed,
                               retroeng::SimRandom* random) {
    map_ = &map;
    transfrm_ = &transfrm;
    mission_ = &mission;
    if (listener != nullptr) {
        out_ = listener;
    } else {
        owned_out_ = std::make_unique<EffectLog>();
        out_ = owned_out_.get();
    }
    if (random != nullptr) {
        random_ = random;
    } else {
        owned_random_.reseed(static_cast<std::uint64_t>(seed));
        random_ = &owned_random_;
    }

    const std::set<int> targeted = BehaviourModel::chain_targets(map);
    std::vector<const MapEntity*> vehicle_markers;
    for (const MapEntity& e : map.entities()) {
        const int off = e.file_offset;
        state_[off] = e.state_byte;
        act_[off] = e.act_type;
        link_[off] = e.link_next;
        if (e.variant() == MapEntityVariant::Mesh && e.hit_points > 0) {
            hp_[off] = static_cast<float>(e.hit_points);
        }

        if (e.marker_type == 2 && e.enemy_type >= ActRules::path_vehicle_first &&
            e.enemy_type <= ActRules::path_vehicle_last) {
            vehicles_.insert(off);
            vehicle_markers.push_back(&e);
        }

        const NodeKind kind =
            BehaviourModel::kind_of(map, e, transfrm, targeted);
        if (kind == NodeKind::None) {
            continue;
        }

        kind_.insert_or_assign(off, kind);
        const int variant = static_cast<int>(e.variant());
        switch (kind) {
            case NodeKind::Mover: {
                MoverState mover;
                mover.entity = &e;
                mover.p = ActRules::mover(e.act_type).value_or(MoverParams{});
                mover.base = BehaviourModel::position(e);
                mover.euler = BehaviourModel::euler(e);
                movers_.insert_or_assign(off, mover);
                break;
            }
            case NodeKind::Trigger: {
                triggers_.insert_or_assign(off, TriggerState{});
                const int flags = e.state_byte & 6;
                if (ActRules::is_prox_chain(e.act_type) ||
                    (e.act_type == ActRules::prox_gate &&
                     (flags == 0 || flags == 6))) {
                    prox_.push_back(off);
                }
                break;
            }
            case NodeKind::Exit:
                exits_.push_back(off);
                touching_[off] = false;
                break;
            case NodeKind::Destructible: {
                const int stages = static_cast<int>(
                    transfrm.stages_of(map.entity_name(e)).size());
                if (stages > 0) {
                    WreckState wreck;
                    wreck.stages = stages;
                    wrecks_.insert_or_assign(off, wreck);
                }
                break;
            }
            case NodeKind::Raw:
                switch (ActRules::rule(e.act_type, variant).kind) {
                    case ActKind::Relay: relays_.push_back(off); break;
                    case ActKind::Water: water_.push_back(off); break;
                    case ActKind::Light: {
                        LightState light;
                        light.enable = e.light_enable;
                        light.intensity = e.light_intensity;
                        lights_.insert_or_assign(off, light);
                        break;
                    }
                    default: break;
                }
                if (e.act_type == ActRules::spawn) {
                    spawns_.push_back(off);
                }
                break;
            default:
                break;
        }

        if (ActRules::is_destructible(e.act_type)) {
            rams_.push_back(off);
        } else if (e.act_type == ActRules::demolish) {
            demolishers_.push_back(off);
        }
    }

    paths_ = behaviour::PathVehicles(*this, vehicle_markers);
}

std::unique_ptr<LevelBehaviour> LevelBehaviour::create(
    const formats::GameData& data, const MapFile& map,
    MissionProgress& mission, BehaviourListener* listener) {
    std::unique_ptr<formats::TransfrmPrs> transfrm =
        std::make_unique<formats::TransfrmPrs>(
            BehaviourModel::load_transfrm(data));
    std::unique_ptr<LevelBehaviour> behaviour =
        std::make_unique<LevelBehaviour>(map, *transfrm, mission, listener);
    behaviour->owned_transfrm_ = std::move(transfrm);
    return behaviour;
}

std::vector<int> LevelBehaviour::movers() const {
    std::vector<int> out;
    out.reserve(movers_.size());
    for (const auto& entry : movers_) {
        out.push_back(entry.first);
    }
    return out;
}

std::vector<int> LevelBehaviour::exits() const { return exits_; }

std::vector<int> LevelBehaviour::triggers() const {
    std::vector<int> out;
    out.reserve(triggers_.size());
    for (const auto& entry : triggers_) {
        out.push_back(entry.first);
    }
    return out;
}

// ---------------------------------------------------------------- reading

int LevelBehaviour::state(int off) const {
    const auto it = state_.find(off);
    return it == state_.end() ? 0 : it->second;
}

int LevelBehaviour::act(int off) const {
    const auto it = act_.find(off);
    return it == act_.end() ? 0 : it->second;
}

int LevelBehaviour::link(int off) const {
    const auto it = link_.find(off);
    return it == link_.end() ? 0 : it->second;
}

bool LevelBehaviour::enabled(int off) const { return (state(off) & 1) != 0; }

bool LevelBehaviour::fires(int off) const {
    return enabled(off) || armed_.count(off) != 0;
}

bool LevelBehaviour::spent(int off) const { return spent_.count(off) != 0; }

bool LevelBehaviour::has_hp(int off) const { return hp_.count(off) != 0; }

float LevelBehaviour::hp(int off) const {
    const auto it = hp_.find(off);
    return it == hp_.end() ? 0.0f : it->second;
}

NodeKind LevelBehaviour::kind_of(int off) const {
    const auto it = kind_.find(off);
    return it == kind_.end() ? NodeKind::None : it->second;
}

int LevelBehaviour::stage_of(int off) const {
    const auto it = wrecks_.find(off);
    return it == wrecks_.end() ? 0 : it->second.stage;
}

MoverTravel LevelBehaviour::mover_progress(int off) const {
    MoverTravel travel;
    const auto it = movers_.find(off);
    if (it != movers_.end()) {
        travel.progress = it->second.progress;
        travel.span = it->second.p.span;
        travel.dir = it->second.dir;
    }
    return travel;
}

bool LevelBehaviour::mover_running(int off) const {
    const auto it = movers_.find(off);
    return it != movers_.end() && it->second.running;
}

bool LevelBehaviour::light_on(int off) const {
    const auto it = lights_.find(off);
    return it != lights_.end() && it->second.enable > 0 &&
           (!it->second.fx_showing || it->second.fx_on);
}

int LevelBehaviour::light_intensity(int off) const {
    const auto it = lights_.find(off);
    return it == lights_.end() ? -1 : it->second.intensity;
}

bool LevelBehaviour::has_light(int off) const {
    return lights_.count(off) != 0;
}

bool LevelBehaviour::is_damageable(int off) const {
    return spent_.count(off) == 0 &&
           (hp_.count(off) != 0 || wrecks_.count(off) != 0 ||
            (state(off) & ActRules::hit_flip_bit) != 0);
}

bool LevelBehaviour::switch_on(int off) const {
    return turned_.count(off) != 0;
}

void LevelBehaviour::clear_enable_of(int offset) {
    if (state_.count(offset) != 0) {
        clear_enable(offset);
    }
}

void LevelBehaviour::path_ended(int vehicle, int last, int end) {
    out_->path_end(vehicle);
    flip(end);
    link_[last] = 0;
}

bool LevelBehaviour::try_get_pose(int offset, EntityPose& pose) const {
    return try_get_pose(offset, 1.0f, pose);
}

bool LevelBehaviour::try_get_pose(int offset, float alpha,
                                  EntityPose& pose) const {
    Mat4 delta = Mat4::identity();
    const auto mover = movers_.find(offset);
    if (mover != movers_.end()) {
        delta = drawn_delta(mover->second, alpha);
    } else if (turned_.count(offset) != 0) {
        const MapEntity* e = map_->try_get_entity_at(offset);
        if (e != nullptr) {
            delta = switch_delta(*e);
        }
    }

    const auto wreck = wrecks_.find(offset);
    pose.delta = delta;
    pose.stage = wreck == wrecks_.end() ? 0 : wreck->second.stage;
    pose.visible = hidden_.count(offset) == 0;
    pose.solid = no_collide_.count(offset) == 0;
    return true;
}

Mat4 LevelBehaviour::drawn_delta(const MoverState& m, float alpha) {
    // A mover glides between the last two ticks; a spin takes the short way
    // round DOS's 2048 units a turn (Interpolation).
    if (alpha >= 1.0f || m.previous == m.progress || m.p.speed <= 0.0f ||
        m.p.family == MoverFamily::Jump) {
        return m.delta;
    }

    const float progress =
        m.p.spins() ? interpolation::lerp_angle(m.previous, m.progress,
                                                alpha, 2048.0f)
                  : m.previous + (m.progress - m.previous) *
                                     std::max(alpha, 0.0f);
    return mover_delta(m, progress);
}

// ---------------------------------------------------------------- save and load

BehaviourSnapshot LevelBehaviour::snapshot() const {
    BehaviourSnapshot s;
    s.records.reserve(state_.size());
    for (const auto& entry : state_) {
        s.records.push_back(
            RecordBytes{entry.first, state(entry.first), act(entry.first),
                        link(entry.first)});
    }

    s.hit_points.reserve(hp_.size());
    for (const auto& entry : hp_) {
        s.hit_points.push_back(HitPointSnapshot{entry.first, entry.second});
    }

    s.spent.assign(spent_.begin(), spent_.end());
    s.cue_spent.assign(cue_spent_.begin(), cue_spent_.end());
    s.hidden.assign(hidden_.begin(), hidden_.end());
    s.no_collide.assign(no_collide_.begin(), no_collide_.end());

    s.movers.reserve(movers_.size());
    for (const auto& entry : movers_) {
        s.movers.push_back(MoverSnapshot{entry.first, entry.second.progress,
                                         entry.second.dir,
                                         entry.second.running});
    }

    s.triggers.reserve(triggers_.size());
    for (const auto& entry : triggers_) {
        s.triggers.push_back(
            TriggerSnapshot{entry.first, entry.second.latched,
                            entry.second.edge_done, entry.second.exit_walked});
    }

    s.doorways.reserve(touching_.size());
    for (const auto& entry : touching_) {
        s.doorways.push_back(DoorwaySnapshot{entry.first, entry.second});
    }

    s.wrecks.reserve(wrecks_.size());
    for (const auto& entry : wrecks_) {
        s.wrecks.push_back(WreckSnapshot{entry.first, entry.second.stage,
                                         entry.second.accum});
    }

    s.lights.reserve(lights_.size());
    for (const auto& entry : lights_) {
        s.lights.push_back(
            LightSnapshot{entry.first, entry.second.enable,
                          entry.second.intensity, entry.second.fx_showing,
                          entry.second.fx_on, entry.second.announced});
    }

    s.light_clock = light_clock_;
    s.paths = paths_.snapshot();
    s.turned.assign(turned_.begin(), turned_.end());
    return s;
}

void LevelBehaviour::hash_into(StateHash& h) const {
    std::uint64_t sum = 0;
    for (const auto& entry : state_) {
        const std::uint64_t value =
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.second)) |
            ((static_cast<std::uint64_t>(
                  static_cast<std::uint32_t>(act(entry.first)))
              << 32) ^
             (static_cast<std::uint64_t>(
                  static_cast<std::uint32_t>(link(entry.first))) *
              0x9E3779B97F4A7C15ULL));
        sum += StateHash::entry(entry.first, value);
    }
    h.add_unordered(sum);

    sum = 0;
    for (const auto& entry : hp_) {
        StateHash piece;
        piece.add(entry.second);
        sum += StateHash::entry(entry.first, piece);
    }
    h.add_unordered(sum);

    const auto sum_of = [](const std::set<int>& set,
                           std::uint64_t salt) -> std::uint64_t {
        std::uint64_t total = 0;
        for (int key : set) {
            total += StateHash::entry(key, salt);
        }
        return total;
    };
    h.add_unordered(sum_of(spent_, 1));
    h.add_unordered(sum_of(cue_spent_, 2));
    h.add_unordered(sum_of(hidden_, 3));
    h.add_unordered(sum_of(no_collide_, 4));
    h.add_unordered(sum_of(armed_, 5));
    h.add_unordered(sum_of(turned_, 6));

    sum = 0;
    for (const auto& entry : movers_) {
        StateHash piece;
        piece.add(entry.second.progress);
        piece.add(entry.second.dir);
        piece.add(entry.second.running);
        sum += StateHash::entry(entry.first, piece);
    }
    h.add_unordered(sum);

    sum = 0;
    for (const auto& entry : triggers_) {
        const std::uint64_t flags =
            (entry.second.latched ? 1ULL : 0ULL) |
            (entry.second.edge_done ? 2ULL : 0ULL) |
            (entry.second.exit_walked ? 4ULL : 0ULL);
        sum += StateHash::entry(entry.first, flags);
    }
    h.add_unordered(sum);

    sum = 0;
    for (const auto& entry : touching_) {
        sum += StateHash::entry(entry.first, entry.second ? 1ULL : 2ULL);
    }
    h.add_unordered(sum);

    sum = 0;
    for (const auto& entry : wrecks_) {
        StateHash piece;
        piece.add(entry.second.stage);
        piece.add(entry.second.accum);
        sum += StateHash::entry(entry.first, piece);
    }
    h.add_unordered(sum);

    sum = 0;
    for (const auto& entry : lights_) {
        StateHash piece;
        piece.add(entry.second.enable);
        piece.add(entry.second.intensity);
        piece.add(entry.second.fx_showing);
        piece.add(entry.second.fx_on);
        piece.add(entry.second.announced);
        sum += StateHash::entry(entry.first, piece);
    }
    h.add_unordered(sum);

    h.add(light_clock_);
    h.add(use_edge_);
    h.add(exit_taken_);
    paths_.hash_into(h);
}

void LevelBehaviour::restore(const BehaviourSnapshot& s) {
    for (const RecordBytes& r : s.records) {
        if (state_.count(r.offset) != 0) {
            state_[r.offset] = r.state & 0xFF;
            act_[r.offset] = r.act;
            link_[r.offset] = r.link;
        }
    }

    hp_.clear();
    for (const HitPointSnapshot& p : s.hit_points) {
        hp_[p.offset] = p.hp;
    }

    refill(spent_, s.spent);
    refill(cue_spent_, s.cue_spent);
    refill(hidden_, s.hidden);
    refill(no_collide_, s.no_collide);
    refill(turned_, s.turned);

    for (const MoverSnapshot& m : s.movers) {
        const auto it = movers_.find(m.offset);
        if (it != movers_.end()) {
            it->second.progress = m.progress;
            it->second.dir = m.dir;
            it->second.running = m.running;
            apply(it->second);
        }
    }

    for (const TriggerSnapshot& t : s.triggers) {
        const auto it = triggers_.find(t.offset);
        if (it != triggers_.end()) {
            it->second.latched = t.latched;
            it->second.edge_done = t.edge_done;
            it->second.exit_walked = t.exit_walked;
        }
    }

    for (const DoorwaySnapshot& d : s.doorways) {
        const auto it = touching_.find(d.offset);
        if (it != touching_.end()) {
            it->second = d.touching;
        }
    }

    for (const WreckSnapshot& w : s.wrecks) {
        const auto it = wrecks_.find(w.offset);
        if (it != wrecks_.end()) {
            it->second.stage = w.stage;
            it->second.accum = w.accum;
        }
    }

    for (const LightSnapshot& l : s.lights) {
        const auto it = lights_.find(l.offset);
        if (it != lights_.end()) {
            it->second.enable = l.enable;
            it->second.intensity = l.intensity;
            it->second.fx_showing = l.fx_showing;
            it->second.fx_on = l.fx_on;
            it->second.announced = l.announced;
        }
    }

    light_clock_ = s.light_clock;
    armed_.clear();
    use_edge_ = false;
    exit_taken_ = false;
    pending_exit_.reset();
    paths_.restore(s.paths);
}

void LevelBehaviour::refill(std::set<int>& set, const std::vector<int>& values) {
    set.clear();
    set.insert(values.begin(), values.end());
}

// ---------------------------------------------------------------- start

void LevelBehaviour::start(const Vec3& feet, const Vec3& eye) {
    for (const auto& entry : kind_) {
        const int off = entry.first;
        if (entry.second == NodeKind::Exit) {
            if (enabled(off)) {
                clear_enable(off);
            }
            continue;
        }
        if (enabled(off)) {
            fire(off);
        }
    }

    arm(feet, eye);
}

void LevelBehaviour::arm(const Vec3& feet, const Vec3& eye) {
    for (int off : prox_) {
        if (inside(off, eye)) {
            triggers_[off].latched = true;
        }
    }
    for (int off : exits_) {
        touching_[off] = within(off, feet);
    }
}

// ---------------------------------------------------------------- the tick

Vec3 LevelBehaviour::tick(float dt, const PlayerProbe& player) {
    // Render interpolation: every mover's place becomes the one the frames glide
    // from (LevelBehaviour.KeepPoses).
    keep_poses();
    if (role_ == LevelRole::Client) {
        return client_tick(dt, player);
    }

    if (player.floor_owner >= MapFile::grid_offset) {
        walk_on(player.floor_owner);
    }

    if (player.use_pressed) {
        use(player);
    }

    light_tick(dt);
    const Vec3 carry = mover_tick(dt, player.feet, player.floor_owner);
    prox_tick(player.eye);
    destruct_tick();
    demolish_tick();
    relay_tick();
    spawn_tick();
    {
        const auto zone = retroeng::Prof::zone(devtools::GameZones::path_vehicles);
        paths_.tick(dt, player.feet);
    }
    water_tick();
    exit_tick(player.feet, player.use_pressed);
    armed_.clear();
    return carry;
}

void LevelBehaviour::use(const PlayerProbe& player) {
    bool done = false;
    if (player.aimed_owner >= 0 && spent_.count(player.aimed_owner) == 0 &&
        map_->try_get_entity_at(player.aimed_owner) != nullptr) {
        done = triggers_.count(player.aimed_owner) != 0
                   ? prox_use(player.aimed_owner, player.eye, true)
                   : activate_prop(player.aimed_owner);
    }

    if (!done) {
        use_nearby(player.eye);
    }

    use_edge_ = true;
}

bool LevelBehaviour::activate_prop(int off) {
    if ((state(off) & 2) == 0) {
        return false;
    }
    flip(off);
    return true;
}

void LevelBehaviour::use_nearby(const Vec3& eye) {
    int best = -1;
    float best_distance = std::numeric_limits<float>::max();
    for (const auto& entry : triggers_) {
        const int off = entry.first;
        if (spent_.count(off) != 0 || !is_wall_button(off)) {
            continue;
        }
        const float distance = (position_of(off) - eye).length();
        if (distance > measure(off) || distance >= best_distance) {
            continue;
        }
        best_distance = distance;
        best = off;
    }

    if (best >= 0) {
        prox_use(best, eye, false);
    }
}

bool LevelBehaviour::prox_use(int off, const Vec3& eye, bool aimed) {
    (void)aimed;
    const auto trigger = triggers_.find(off);
    if (trigger == triggers_.end()) {
        return false;
    }
    TriggerState& t = trigger->second;

    const int a = act(off);
    const bool measured = runs(off);
    if (!is_wall_button(off) && measured && !inside(off, eye)) {
        return false;
    }

    if ((state(off) & 2) == 0 && !measured) {
        return false;
    }

    const bool chain = ActRules::is_prox_chain(a);
    if (chain && !enabled(off)) {
        return false;
    }

    if (a == ActRules::prox_gate) {
        turn_switch(off);
        t.edge_done = true;
        if (chain_exit(off) >= 0) {
            return use_exit_through(off);
        }
    }

    flip(off);
    if (chain) {
        clear_enable(off);
    }
    return true;
}

void LevelBehaviour::walk_on(int off) {
    const int st = state(off);
    if ((st & ActRules::pad_bit) == 0 || spent_.count(off) != 0 ||
        state_.count(off) == 0) {
        return;
    }

    set_state(off, st & ~ActRules::pad_bit);
    out_->pad(off);
    flip(off);
}

void LevelBehaviour::prox_tick(const Vec3& eye) {
    if (use_edge_ && !exit_taken_) {
        const int gate = gate_to_exit(eye);
        if (gate >= 0) {
            if (!triggers_[gate].edge_done) {
                // Not twice in a tick: the key's own press already turned it.
                turn_switch(gate);
            }
            use_exit_through(gate);
        }
    }

    for (int off : prox_) {
        if (is_wall_button(off) || spent_.count(off) != 0) {
            continue;
        }
        prox_watch(off, eye);
    }

    use_edge_ = false;
    for (auto& entry : triggers_) {
        entry.second.edge_done = false;
    }
}

void LevelBehaviour::prox_watch(int off, const Vec3& eye) {
    const auto it = triggers_.find(off);
    if (it == triggers_.end()) {
        return;
    }
    TriggerState& t = it->second;

    const bool here = inside(off, eye);
    const int a = act(off);
    if (a == ActRules::prox_gate) {
        if (use_edge_ && here && !t.edge_done && chain_exit(off) < 0) {
            flip(off);
            turn_switch(off);
        }
        return;
    }

    const bool chain = ActRules::is_prox_chain(a);
    if (chain && !enabled(off)) {
        return;
    }

    if (here && !t.latched) {
        t.latched = true;
        flip(off);
        if (chain) {
            clear_enable(off);
        }
    } else if (!here && t.latched) {
        t.latched = false;
    }
}

int LevelBehaviour::gate_to_exit(const Vec3& eye) const {
    for (int off : prox_) {
        if (act(off) == ActRules::prox_gate && spent_.count(off) == 0 &&
            inside(off, eye) && chain_exit(off) >= 0) {
            return off;
        }
    }
    return -1;
}

bool LevelBehaviour::use_exit_through(int gate) {
    if (exit_taken_) {
        return false;
    }

    const int exit = chain_exit(gate);
    if (exit < 0 ||
        std::find(exits_.begin(), exits_.end(), exit) == exits_.end()) {
        return false;
    }

    TriggerState& t = triggers_[gate];
    if (!t.exit_walked) {
        t.exit_walked = true;
        flip(gate);
    }

    if (exit_taken_) {
        return true;
    }

    set_state(exit, state(exit) | 1);
    return fire_exit(exit);
}

int LevelBehaviour::chain_exit(int off) const {
    std::set<int> seen;
    int cur = off;
    while (cur > 0 && seen.insert(cur).second) {
        if (act(cur) == ActRules::exit_act) {
            return cur;
        }
        cur = link(cur);
    }
    return -1;
}

bool LevelBehaviour::runs(int off) const {
    const int a = act(off);
    if (ActRules::is_prox_chain(a)) {
        return true;
    }
    const int flags = state(off) & 6;
    return a == ActRules::prox_gate && (flags == 0 || flags == 6);
}

void LevelBehaviour::turn_switch(int off) {
    if ((state(off) & ActRules::wall_button_bit) == 0) {
        return;
    }
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr || !BehaviourModel::is_switch(*e)) {
        return;
    }
    if (turned_.erase(off) == 0) {
        turned_.insert(off);
    }
}

Mat4 LevelBehaviour::switch_delta(const MapEntity& e) {
    Vec3 euler = BehaviourModel::euler(e);
    const Vec3 at = BehaviourModel::position(e);
    const Mat4 placed = BehaviourModel::placement(euler, at);
    euler.y = std::fmod(
        euler.y + static_cast<float>(BehaviourModel::switch_turn), 2048.0f);
    const Mat4 turned = BehaviourModel::placement(euler, at);
    Mat4 inv;
    return placed.try_invert(inv) ? inv * turned : Mat4::identity();
}

bool LevelBehaviour::is_wall_button(int off) const {
    if ((state(off) & ActRules::wall_button_bit) == 0) {
        return false;
    }
    const MapEntity* e = map_->try_get_entity_at(off);
    return e != nullptr && e->variant() == MapEntityVariant::Mesh &&
           e->name_index >= 0;
}

float LevelBehaviour::measure(int off) const {
    switch (act(off)) {
        case ActRules::prox_chain_a:
            return ActRules::prox_chain_a_radius;
        case ActRules::prox_chain_b:
            return ActRules::prox_chain_b_radius;
        default:
            return ActRules::prox_gate_radius + ActRules::player_radius;
    }
}

bool LevelBehaviour::inside(int off, const Vec3& eye) const {
    return (position_of(off) - eye).length() <= measure(off);
}

Vec3 LevelBehaviour::position_of(int off) const {
    const MapEntity* e = map_->try_get_entity_at(off);
    return e == nullptr ? Vec3{} : BehaviourModel::position(*e);
}

// ---------------------------------------------------------------- exits

bool LevelBehaviour::within(int off, const Vec3& feet) const {
    const Vec3 p = position_of(off);
    if (std::fabs(feet.y - p.y) > ActRules::prox_vertical_window) {
        return false;
    }
    const float dx = feet.x - p.x;
    const float dz = feet.z - p.z;
    return std::sqrt(dx * dx + dz * dz) <= ActRules::teleport_touch_radius;
}

void LevelBehaviour::exit_tick(const Vec3& feet, bool use) {
    for (int off : exits_) {
        const bool here = within(off, feet);
        if (here && !touching_[off]) {
            // Touching the doorway arms it (port rule).
            set_state(off, state(off) | 1);
        }

        touching_[off] = here;
        if (armed_.count(off) != 0) {
            set_state(off, state(off) | 1);
            fire_exit(off);
        }
    }

    // The use key takes an armed doorway the feet touch (activate_teleport).
    if (use && !exit_taken_) {
        for (int off : exits_) {
            if (enabled(off) && within(off, feet) && fire_exit(off)) {
                break;
            }
        }
    }
}

bool LevelBehaviour::fire_exit(int off) {
    if (exit_taken_ || !enabled(off)) {
        return false;
    }
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr) {
        return false;
    }

    clear_enable(off);  // one-shot (0x138081)
    exit_taken_ = true;
    ExitRequest request;
    request.source = off;
    request.target_map = e->param16;
    request.marker_set = e->param8;
    pending_exit_ = request;
    out_->exit(request);
    return true;
}

void LevelBehaviour::exit_refused() {
    exit_taken_ = false;
    pending_exit_.reset();
}

// ---------------------------------------------------------------- ObjFlipLink

void LevelBehaviour::flip(int start) {
    std::set<int> visited;
    const bool by_prox = ActRules::is_prox_chain(act(start));
    std::vector<int> stack;
    stack.push_back(start);
    while (!stack.empty()) {
        const int off = stack.back();
        stack.pop_back();
        if (!visited.insert(off).second || state_.count(off) == 0) {
            continue;
        }

        const int a = act(off);
        int s = state(off) ^ 1;
        bool touched_exit = false;
        if (a == ActRules::prox_gate) {
            s |= 1;
        } else if (by_prox && a == ActRules::exit_act && enabled(off)) {
            // A doorway armed by the port's touch when a proximity chain
            // reaches it: the chain is the rise DOS would have fired on
            // (Godot trigger_runtime.flip).
            s |= 1;
            touched_exit = true;
        }

        set_state(off, s);
        if ((s & 1) != 0) {
            armed_.insert(off);
            fire(off);
            if (touched_exit && enabled(off)) {
                armed_.erase(off);
                set_state(off, state(off) & ~1);
            }
        } else if (kind_of(off) == NodeKind::SoundLoop) {
            out_->loop_stop(off);
        }

        const MapEntity* record = map_->try_get_entity_at(off);
        if (record != nullptr && record->is_actor()) {
            break;
        }

        const int next = link(off);
        if (next > 0) {
            stack.push_back(next);
        }
    }
}

void LevelBehaviour::fire(int off) {
    if (vehicles_.count(off) != 0) {
        out_->path_start(off);
        return;
    }

    const auto kind = kind_.find(off);
    const MapEntity* e = map_->try_get_entity_at(off);
    if (kind == kind_.end() || e == nullptr) {
        return;
    }

    if (role_ == LevelRole::Server &&
        (kind->second == NodeKind::SoundCue ||
         kind->second == NodeKind::Voice ||
         kind->second == NodeKind::SoundLoop)) {
        fired_.push_back(off);  // a cue no state byte can tell a client about
    }

    const Vec3 at = BehaviourModel::position(*e);
    bool retire = false;
    switch (kind->second) {
        case NodeKind::SoundCue: {
            const auto& table = ActRules::sound_one_shot();
            const auto it = table.find(e->act_type);
            out_->sound(off, it == table.end() ? -1 : it->second, at);
            break;
        }
        case NodeKind::Voice:
            out_->voice(off, e->param16, at);
            break;
        case NodeKind::SoundLoop:
            out_->loop_start(off,
                             e->variant() == MapEntityVariant::Sprite
                                 ? e->param16
                                 : -1,
                             at);
            break;
        case NodeKind::Message:
            if (cue_spent_.insert(off).second) {
                const int index = e->act_type - ActRules::hint_first;
                out_->hint(off, index, mission_->hint_text(index));
            }
            retire = true;
            break;
        case NodeKind::Objective:
            if (cue_spent_.insert(off).second) {
                if (e->act_type == ActRules::fail) {
                    mission_->fail();
                    out_->mission_failed(off);
                } else {
                    const int index =
                        e->act_type - ActRules::objective_first;
                    const bool was_complete = mission_->complete();
                    const std::string text = mission_->take(index);
                    out_->objective(off, index, mission_->left(), text);
                    if (mission_->complete() && !was_complete) {
                        out_->mission_complete();
                    }
                }
            }
            retire = true;
            break;
        case NodeKind::Exit:
            fire_exit(off);
            break;
        default:
            return;  // no cue of its own: a level kind or a sweep's
    }

    if (ActRules::rule(e->act_type).on_fire != OnFire::None) {
        clear_enable(off);
    }

    if (retire) {
        act_[off] = 0xFF;
    }
}

void LevelBehaviour::set_state(int off, int value) {
    state_[off] = value & 0xFF;
}

void LevelBehaviour::clear_enable(int off) { state_[off] = state(off) & ~1; }

// ---------------------------------------------------------------- movers

Vec3 LevelBehaviour::mover_tick(float dt, const Vec3& feet, int floor_owner) {
    Vec3 carry;
    for (auto& entry : movers_) {
        const int off = entry.first;
        MoverState& m = entry.second;
        const Mat4 before = m.delta;
        mover_watch(off, m, dt);
        if (off == floor_owner && !(before == m.delta)) {
            Mat4 inv;
            if (before.try_invert(inv)) {
                carry = (inv * m.delta).transform_point(feet) - feet;
            }
        }
    }
    return carry;
}

void LevelBehaviour::mover_watch(int off, MoverState& m, float dt) {
    if (!enabled(off)) {
        if (m.running && !m.p.spins()) {
            out_->mover_stop(off);
        }
        m.running = false;
        return;
    }

    if (m.p.spins()) {
        if (!m.running) {
            m.running = true;
            out_->spin(off);
        }
        m.progress = std::fmod(m.progress + m.p.speed * dt, 2048.0f);
        apply(m);
        return;
    }

    if (m.p.span == 0.0f) {
        // A zero slide: flips its parity, clears its bit, never moves.
        out_->mover_start(off, m.p.family, m.p.axis, 0.0f, 0.0f);
        clear_enable(off);
        m.dir = -m.dir;
        return;
    }

    const float target = m.dir > 0.0f ? m.p.span : 0.0f;
    if (!m.running) {
        m.running = true;
        out_->mover_start(off, m.p.family, m.p.axis,
                          (target - m.progress) * m.p.sign, m.p.speed);
    }

    const float step = m.p.speed > 0.0f ? m.p.speed * dt
                                        : std::numeric_limits<float>::max();
    m.progress = std::fabs(target - m.progress) <= step
                     ? target
                     : m.progress + ((target - m.progress) > 0.0f ? 1.0f : -1.0f) * step;
    apply(m);
    if (m.progress == target) {
        clear_enable(off);  // arrived: self-disable
        m.dir = -m.dir;     // the next activation reverses
        m.running = false;
        out_->mover_stop(off);
    }
}

Mat4 LevelBehaviour::mover_delta(const MoverState& m, float progress) {
    const float d = progress * m.p.sign;
    const Mat4 placed = BehaviourModel::placement(m.euler, m.base);
    switch (m.p.family) {
        case MoverFamily::Slide:
        case MoverFamily::Jump:
            return Mat4::create_translation(dos_axis(m.p.axis) * d);
        case MoverFamily::Slide5F:
            // Straight down the level's Y whatever the record's turn
            // (0x1385a0 adds to its Y).
            return Mat4::create_translation(dos_axis(1) * d);
        default:
            break;
    }

    Vec3 euler = m.euler;
    switch (m.p.axis) {
        case 0: euler.x += d; break;
        case 1: euler.y += d; break;
        default: euler.z += d; break;
    }

    const Mat4 now = BehaviourModel::placement(euler, m.base);
    Mat4 inv;
    return placed.try_invert(inv) ? inv * now : Mat4::identity();
}

void LevelBehaviour::apply(MoverState& m) {
    m.delta = mover_delta(m, m.progress);
}

void LevelBehaviour::keep_poses() {
    for (auto& entry : movers_) {
        entry.second.previous = entry.second.progress;
    }
}

Vec3 LevelBehaviour::dos_axis(int axis) {
    switch (axis) {
        case 1: return Vec3{0.0f, -1.0f, 0.0f};
        case 2: return Vec3{0.0f, 0.0f, -1.0f};
        default: return Vec3{1.0f, 0.0f, 0.0f};
    }
}

// ---------------------------------------------------------------- lights

void LevelBehaviour::light_tick(float dt) {
    if (lights_.empty()) {
        return;
    }

    light_clock_ += dt;
    const bool fx = light_clock_ >= ActRules::light_fx_tick;
    if (fx) {
        light_clock_ = 0.0f;
    }

    for (auto& entry : lights_) {
        light_watch(entry.first, entry.second, fx);
    }
}

void LevelBehaviour::light_watch(int off, LightState& l, bool fx) {
    if (!fires(off)) {
        l.announced = false;
        if (l.fx_showing) {
            l.fx_showing = false;
            l.fx_on = true;
            out_->light(off, "steady", light_on(off), l.intensity, false);
        }
        return;
    }

    const int a = act(off);
    const char* op = ActRules::light_op(a);
    const bool announce = !l.announced;
    l.announced = true;

    if (role_ == LevelRole::Client && a != ActRules::light_flicker &&
        a != ActRules::light_strobe) {
        return;  // a switch or a fade: the server's, shown as it arrives
    }

    if (a == ActRules::light_toggle) {
        l.enable = l.enable != 0 ? -l.enable : 1;
        clear_enable(off);
    } else if (a == ActRules::light_flicker || a == ActRules::light_strobe) {
        if (!fx) {
            return;
        }
        l.fx_showing = true;
        if (a == ActRules::light_strobe || random_->next_double() < 0.5) {
            l.fx_on = !l.fx_on;
        }
    } else {
        float f = static_cast<float>(a - 0x0C) / 4.0f;
        if (a >= 0x10) {
            f = -f;
        }
        l.intensity =
            std::max(static_cast<int>(l.intensity * (1.0f + f)), 0);
        clear_enable(off);
    }

    out_->light(off, op, light_on(off), l.intensity, announce);
}

// ---------------------------------------------------------------- relays, spawns,
// water

void LevelBehaviour::relay_tick() {
    for (int off : relays_) {
        const int left = mission_->left();
        if (!enabled(off) || left <= 0 || left != ActRules::relay_at) {
            continue;
        }
        flip(off);
        clear_enable(off);
    }
}

void LevelBehaviour::spawn_tick() {
    for (int off : spawns_) {
        if (!fires(off)) {
            continue;
        }
        clear_enable(off);
        const MapEntity* e = map_->try_get_entity_at(off);
        out_->spawn(off, e == nullptr ? 0 : e->param16);
    }
}

void LevelBehaviour::water_tick() {
    for (int off : water_) {
        if (!fires(off)) {
            continue;
        }
        const auto& table = ActRules::water_acts();
        const auto it = table.find(act(off));
        if (it == table.end()) {
            continue;
        }
        const WaterAct& cfg = it->second;

        clear_enable(off);
        if (cfg.partner != 0) {
            act_[off] = cfg.partner;  // next time it goes the other way
        }

        if (cfg.delta == 0) {
            out_->water(off, position_of(off).y, true);
        } else {
            out_->water(off, -static_cast<float>(cfg.delta), false);
        }
    }
}

// ---------------------------------------------------------------- damage

bool LevelBehaviour::hit(int off, float damage) {
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr) {
        return false;
    }

    if (role_ == LevelRole::Client) {
        // The shooter detects the hit, the server owns what it comes to: an
        // intent, and nothing changes here until the server's delta says so.
        if (spent_.count(off) == 0 && std::isfinite(damage) && damage > 0.0f) {
            if (intent) {
                intent(LevelIntent{LevelIntentKind::Hit, off, Vec3{}, damage});
            }
        }
        return false;
    }

    note_hitter(off);
    const bool was_spent = spent_.count(off) != 0;
    const bool has_hp = hp_.count(off) != 0 &&
                        e->variant() == MapEntityVariant::Mesh && !was_spent;
    const bool depleted = has_hp && hp_[off] - damage <= 0.0f;
    bool acted = false;
    const int st = state(off);
    if ((st & 6) != 0) {
        if (wrecks_.count(off) != 0) {
            acted = advance(off);
        } else if (!was_spent && ((st & 2) != 0 || ((st & 4) != 0 && depleted))) {
            flip(off);
            acted = true;
        }
    }

    if (has_hp) {
        hp_[off] -= damage;
        acted = true;
        if (depleted) {
            spent_.insert(off);
            destroy(off);
        }
    }

    return acted;
}

void LevelBehaviour::robot_act(int act, int marker) {
    if (act >= ActRules::objective_first && act <= ActRules::objective_last) {
        const int index = act - ActRules::objective_first;
        const bool was_complete = mission_->complete();
        const std::string text = mission_->take(index);
        out_->objective(marker, index, mission_->left(), text);
        if (mission_->complete() && !was_complete) {
            out_->mission_complete();
        }
    } else if (act >= ActRules::hint_first && act <= ActRules::hint_last) {
        const int index = act - ActRules::hint_first;
        out_->hint(marker, index, mission_->hint_text(index));
    } else if (act == ActRules::fail) {
        mission_->fail();
        out_->mission_failed(marker);
    }
}

void LevelBehaviour::demolish(int off) {
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr || spent_.count(off) != 0 ||
        e->variant() != MapEntityVariant::Mesh) {
        return;
    }

    float points = hp(off);
    if (hp_.count(off) == 0 || points <= 0.0f) {
        points = 1.0f;
        hp_[off] = points;
    }

    out_->demolish(off, points);
    hit(off, points + 1.0f);
}

void LevelBehaviour::destruct_tick() {
    for (int off : rams_) {
        if (!fires(off)) {
            continue;
        }
        clear_enable(off);
        if (wrecks_.count(off) != 0) {
            break_down(off);
        }
    }
}

void LevelBehaviour::demolish_tick() {
    for (int off : demolishers_) {
        if (!fires(off)) {
            continue;
        }
        clear_enable(off);
        demolish(off);
    }
}

bool LevelBehaviour::advance(int off) {
    const auto it = wrecks_.find(off);
    if (it == wrecks_.end()) {
        return false;
    }
    WreckState& w = it->second;
    const int last = w.stages - 1;
    if (w.stage >= last) {
        return false;
    }

    w.accum += ActRules::destruct_per_stage;
    const int stage = std::min(
        static_cast<int>(w.accum / ActRules::destruct_per_stage), last);
    if (stage != w.stage) {
        w.stage = stage;
        out_->stage(off, stage, w.stages);
    }
    return true;
}

void LevelBehaviour::break_down(int off) {
    const auto it = wrecks_.find(off);
    if (spent_.count(off) != 0 || it == wrecks_.end()) {
        return;
    }
    if (!advance(off) || it->second.stage < it->second.stages - 1) {
        return;
    }

    // The last stage stands and collides (MAP.248's wall keeps its hole,
    // MAP.239's dance floor holds): 0x120833 only swaps the model, the record
    // stays in its cell. Spent, not removed.
    spent_.insert(off);
    hp_[off] = 0.0f;
    destroy(off, false);
}

void LevelBehaviour::destroy(int off, bool removed) {
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr) {
        return;
    }

    if (removed) {
        hidden_.insert(off);
        no_collide_.insert(off);
    }

    DestroyEvent event;
    event.source = off;
    event.position = BehaviourModel::position(*e);
    event.destroy_type = e->link ? e->link->destroy_type : 0;
    event.destroy_param = e->link ? e->link->destroy_param : 0;
    event.removed = removed;
    out_->destroyed(event);
}

// ---------------------------------------------------------------- colliders

bool LevelBehaviour::is_dynamic(const MapEntity& e) const {
    return BehaviourModel::is_dynamic(*map_, e, *transfrm_);
}

DynamicColliders LevelBehaviour::build_colliders(
    const formats::GameData& data) {
    DynamicColliders colliders(this);
    std::map<std::string, std::vector<std::array<Vec3, 3>>> cache;

    std::unique_ptr<formats::BsaArchive> objects;
    std::unique_ptr<formats::BsaArchive> enemies;
    if (data.exists("MDMDOBJS.BSA")) {
        objects = data.open_archive("MDMDOBJS.BSA");
    }
    if (data.exists("MDMDENMS.BSA")) {
        enemies = data.open_archive("MDMDENMS.BSA");
    }

    const auto faces = [&](const std::string& name)
        -> const std::vector<std::array<Vec3, 3>>& {
        const std::string key = lower(name);
        const auto cached = cache.find(key);
        if (cached != cache.end()) {
            return cached->second;
        }

        std::vector<std::array<Vec3, 3>> result;
        const std::string file = name + ".3D";
        std::optional<std::vector<std::uint8_t>> bytes;
        if (objects != nullptr) {
            bytes = objects->read(file);
        }
        if ((!bytes || bytes->empty()) && enemies != nullptr) {
            bytes = enemies->read(file);
        }
        if (bytes && !bytes->empty()) {
            const std::optional<formats::Model3D> model =
                formats::Model3D::parse(*bytes);
            if (model.has_value()) {
                result = LevelCollision::faces(*model);
            }
        }
        return cache.emplace(key, std::move(result)).first->second;
    };

    for (const MapEntity& e : map_->entities()) {
        if (!BehaviourModel::is_dynamic(*map_, e, *transfrm_)) {
            continue;
        }
        if (map_->entity_name(e).empty()) {
            continue;
        }

        const Mat4 placed = BehaviourModel::placement(
            BehaviourModel::euler(e), BehaviourModel::position(e));
        std::vector<std::vector<retroeng::physics::Triangle>> stages;
        for (const std::string& name :
             BehaviourModel::stage_meshes(*map_, e, *transfrm_)) {
            const std::vector<std::array<Vec3, 3>>& tris = faces(name);
            std::vector<retroeng::physics::Triangle> out;
            out.reserve(tris.size());
            for (const std::array<Vec3, 3>& t : tris) {
                out.push_back(retroeng::physics::Triangle{
                    placed.transform_point(t[0]),
                    placed.transform_point(t[1]),
                    placed.transform_point(t[2]), e.file_offset});
            }
            stages.push_back(std::move(out));
        }

        bool any = false;
        for (const auto& stage : stages) {
            if (!stage.empty()) {
                any = true;
                break;
            }
        }
        if (any) {
            colliders.add(e.file_offset, std::move(stages));
        }
    }

    return colliders;
}

// ---------------------------------------------------------------- network
// (LevelBehaviour.Net.cs)

Vec3 LevelBehaviour::client_tick(float dt, const PlayerProbe& player) {
    if (player.use_pressed && intent) {
        intent(LevelIntent{LevelIntentKind::Use, player.aimed_owner, player.eye,
                           0.0f});
    }

    light_tick(dt);
    const Vec3 carry = mover_tick(dt, player.feet, player.floor_owner);
    armed_.clear();
    return carry;
}

void LevelBehaviour::note_hitter(int off) {
    if (role_ == LevelRole::Server) {
        hit_by_[off] = current_actor();
    }
}

int LevelBehaviour::breaker_of(int off) const {
    const auto found = hit_by_.find(off);
    return found == hit_by_.end() ? 0 : found->second;
}

void LevelBehaviour::run_as(int actor, const std::function<void()>& action) {
    const std::optional<int> was = actor_;
    actor_ = actor;
    if (action) {
        action();
    }
    actor_ = was;
}

void LevelBehaviour::reset_to(const BehaviourSnapshot& start) {
    restore(start);
    hit_by_.clear();
    fired_.clear();
    for (auto& entry : body_latched_) {
        entry.second.clear();
    }
}

std::vector<int> LevelBehaviour::records() const {
    std::vector<int> out;
    out.reserve(state_.size());
    for (const auto& entry : state_) {  // std::map: file order
        out.push_back(entry.first);
    }
    return out;
}

bool LevelBehaviour::try_position_of(int off, Vec3& at) const {
    const MapEntity* e = map_->try_get_entity_at(off);
    if (e == nullptr) {
        at = Vec3{};
        return false;
    }
    at = BehaviourModel::position(*e);
    return true;
}

int LevelBehaviour::map_signature() const {
    std::uint32_t h = 2166136261u;
    const auto mix = [&h](int v) {
        for (int i = 0; i < 4; ++i) {
            h = (h ^ static_cast<std::uint8_t>(
                         static_cast<std::uint32_t>(v) >> (8 * i))) *
                16777619u;
        }
    };

    const std::vector<MapEntity>& entities = map_->entities();
    mix(static_cast<int>(entities.size()));
    for (const MapEntity& e : entities) {
        mix(e.file_offset);
        mix(e.state_byte);
        mix(e.act_type);
        mix(e.link_next);
        mix(static_cast<int>(e.variant()));
    }
    return static_cast<int>(h);
}

LevelNetRecord LevelBehaviour::capture(int off) const {
    LevelNetRecord row;
    row.offset = off;
    row.state = static_cast<std::uint8_t>(state(off));
    row.act = static_cast<std::uint8_t>(act(off));
    row.link = link(off);

    NetRecordFlags flags = NetRecordFlags::None;
    if (spent_.count(off) != 0) {
        flags |= NetRecordFlags::Spent;
    }
    if (cue_spent_.count(off) != 0) {
        flags |= NetRecordFlags::CueSpent;
    }
    if (hidden_.count(off) != 0) {
        flags |= NetRecordFlags::Hidden;
    }
    if (no_collide_.count(off) != 0) {
        flags |= NetRecordFlags::NoCollide;
    }
    if (turned_.count(off) != 0) {
        flags |= NetRecordFlags::Turned;
    }

    if (const auto found = hp_.find(off); found != hp_.end()) {
        flags |= NetRecordFlags::HasHp;
        row.hp = found->second;
    }

    if (const auto found = wrecks_.find(off); found != wrecks_.end()) {
        flags |= NetRecordFlags::Wreck;
        row.stage =
            static_cast<std::uint8_t>(std::min(found->second.stage, 255));
        row.accum = found->second.accum;
    }

    if (const auto found = movers_.find(off); found != movers_.end()) {
        flags |= NetRecordFlags::Mover;
        row.progress = found->second.progress;
        row.dir = found->second.dir < 0.0f ? -1 : 1;
        row.running = found->second.running;
    }

    if (const auto found = lights_.find(off); found != lights_.end()) {
        flags |= NetRecordFlags::Light;
        row.light_enable = found->second.enable;
        row.light_intensity = found->second.intensity;
    }

    row.flags = flags;
    return row;
}

std::vector<int> LevelBehaviour::take_fired() {
    std::vector<int> fired;
    fired.swap(fired_);
    return fired;
}

namespace {

void put_flag(std::set<int>& set, int off, bool on) {
    if (on) {
        set.insert(off);
    } else {
        set.erase(off);
    }
}

}  // namespace

void LevelBehaviour::apply_net(const LevelNetRecord& r, bool present) {
    const int off = r.offset;
    if (state_.count(off) == 0) {
        return;
    }

    const bool was_on = enabled(off);
    const bool was_spent = spent_.count(off) != 0;
    state_[off] = r.state;
    act_[off] = r.act;
    link_[off] = r.link;
    if (r.has(NetRecordFlags::HasHp)) {
        hp_[off] = r.hp;
    } else {
        hp_.erase(off);
    }

    put_flag(spent_, off, r.has(NetRecordFlags::Spent));
    put_flag(cue_spent_, off, r.has(NetRecordFlags::CueSpent));
    put_flag(hidden_, off, r.has(NetRecordFlags::Hidden));
    put_flag(no_collide_, off, r.has(NetRecordFlags::NoCollide));
    put_flag(turned_, off, r.has(NetRecordFlags::Turned));

    if (r.has(NetRecordFlags::Mover)) {
        if (const auto found = movers_.find(off); found != movers_.end()) {
            MoverState& m = found->second;
            m.progress = r.progress;
            m.dir = r.dir < 0 ? -1.0f : 1.0f;
            apply(m);
        }
    }

    if (r.has(NetRecordFlags::Wreck)) {
        if (const auto found = wrecks_.find(off); found != wrecks_.end()) {
            WreckState& w = found->second;
            const int stage = std::min(static_cast<int>(r.stage), w.stages - 1);
            w.accum = r.accum;
            if (stage != w.stage) {
                w.stage = stage;
                if (present) {
                    out_->stage(off, stage, w.stages);
                }
            }
        }
    }

    if (r.has(NetRecordFlags::Light)) {
        const auto found = lights_.find(off);
        if (found != lights_.end() &&
            (found->second.enable != r.light_enable ||
             found->second.intensity != r.light_intensity)) {
            LightState& l = found->second;
            l.enable = r.light_enable;
            l.intensity = r.light_intensity;
            out_->light(off, ActRules::light_op(act(off)), light_on(off),
                        l.intensity, true);
        }
    }

    // A loop the server has switched off: nothing else would stop it.
    if (was_on && !enabled(off) && kind_of(off) == NodeKind::SoundLoop) {
        out_->loop_stop(off);
    }

    if (present && !was_spent && spent_.count(off) != 0) {
        if (const MapEntity* e = map_->try_get_entity_at(off)) {
            DestroyEvent event;
            event.source = off;
            event.position = BehaviourModel::position(*e);
            event.destroy_type = e->link ? e->link->destroy_type : 0;
            event.destroy_param = e->link ? e->link->destroy_param : 0;
            event.removed = hidden_.count(off) != 0;
            out_->destroyed(event);
        }
    }
}

void LevelBehaviour::present_fire(int off) {
    const auto kind = kind_.find(off);
    const MapEntity* e = map_->try_get_entity_at(off);
    if (kind == kind_.end() || e == nullptr) {
        return;
    }

    const Vec3 at = BehaviourModel::position(*e);
    switch (kind->second) {
        case NodeKind::SoundCue: {
            const auto& table = ActRules::sound_one_shot();
            const auto it = table.find(e->act_type);
            out_->sound(off, it == table.end() ? -1 : it->second, at);
            break;
        }
        case NodeKind::Voice:
            out_->voice(off, e->param16, at);
            break;
        case NodeKind::SoundLoop:
            out_->loop_start(off,
                             e->variant() == MapEntityVariant::Sprite
                                 ? e->param16
                                 : -1,
                             at);
            break;
        default:
            break;
    }
}

bool LevelBehaviour::remote_use(const Vec3& eye, int aimed) {
    if (role_ != LevelRole::Server) {
        return false;
    }

    bool done = false;
    if (aimed >= 0 && spent_.count(aimed) == 0 &&
        map_->try_get_entity_at(aimed) != nullptr) {
        done = triggers_.count(aimed) != 0
                   ? chain_exit(aimed) < 0 && prox_use(aimed, eye, true)
                   : activate_prop(aimed);
    }

    if (!done) {
        int best = -1;
        float best_distance = std::numeric_limits<float>::max();
        for (const auto& entry : triggers_) {
            const int off = entry.first;
            if (spent_.count(off) != 0 || !is_wall_button(off) ||
                chain_exit(off) >= 0) {
                continue;
            }

            const float distance = (position_of(off) - eye).length();
            if (distance <= measure(off) && distance < best_distance) {
                best = off;
                best_distance = distance;
            }
        }

        if (best >= 0) {
            done = prox_use(best, eye, false);
        }
    }

    for (const int off : prox_) {
        if (is_wall_button(off) || spent_.count(off) != 0 ||
            act(off) != ActRules::prox_gate || chain_exit(off) >= 0) {
            continue;
        }

        const auto trigger = triggers_.find(off);
        if (trigger == triggers_.end()) {
            continue;
        }
        TriggerState& t = trigger->second;
        if (!t.edge_done && inside(off, eye)) {
            flip(off);
            turn_switch(off);
            t.edge_done = true;
            done = true;
        }
    }

    return done;
}

void LevelBehaviour::body_prox(int body, const Vec3& eye) {
    if (role_ != LevelRole::Server) {
        return;
    }

    std::set<int>& latched = body_latched_[body];
    for (const int off : prox_) {
        const int a = act(off);
        if (is_wall_button(off) || spent_.count(off) != 0 ||
            a == ActRules::prox_gate) {
            continue;
        }

        const bool chain = ActRules::is_prox_chain(a);
        if (chain && !enabled(off)) {
            continue;
        }

        const bool here = inside(off, eye);
        if (here && latched.insert(off).second) {
            flip(off);
            if (chain) {
                clear_enable(off);
            }
        } else if (!here) {
            latched.erase(off);
        }
    }
}

void LevelBehaviour::arm_body(int body, const Vec3& eye) {
    std::set<int> latched;
    for (const int off : prox_) {
        if (inside(off, eye)) {
            latched.insert(off);
        }
    }
    body_latched_[body] = std::move(latched);
}

void LevelBehaviour::forget_body(int body) { body_latched_.erase(body); }

}  // namespace skynet::behaviour
