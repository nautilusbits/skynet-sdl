// Port of SkyNet.Game/Net/DmLevel.cs.

#include "net/dm_level.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "net/dm_avatar.h"
#include "net/dm_protocol.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/damage.h"

namespace skynet::net {

namespace beh = behaviour;

namespace {

float finite_or_throw(float value) {
    if (!std::isfinite(value)) {
        throw retroeng::net::NetReadException("not a number");
    }
    return value;
}

}  // namespace

// ---- the wire ----

void LevelUpdate::write(retroeng::net::NetWriter& w) const {
    w.begin(DmMsg::level_state)
        .u8(static_cast<std::uint8_t>(reset ? 2 : whole ? 1 : 0))
        .i32(signature)
        .u16(static_cast<std::uint16_t>(records.size()));
    for (const beh::LevelNetRecord& r : records) {
        w.i32(r.offset)
            .u8(r.state)
            .u8(r.act)
            .i32(r.link)
            .u16(static_cast<std::uint16_t>(r.flags));
        if (r.has(beh::NetRecordFlags::HasHp)) {
            w.f32(r.hp);
        }
        if (r.has(beh::NetRecordFlags::Wreck)) {
            w.u8(r.stage).f32(r.accum);
        }
        if (r.has(beh::NetRecordFlags::Mover)) {
            w.f32(r.progress)
                .u8(static_cast<std::uint8_t>(r.dir))
                .boolean(r.running);
        }
        if (r.has(beh::NetRecordFlags::Light)) {
            w.i32(r.light_enable).i32(r.light_intensity);
        }
    }

    w.u16(static_cast<std::uint16_t>(fired.size()));
    for (const int off : fired) {
        w.i32(off);
    }
}

LevelUpdate LevelUpdate::read(retroeng::net::NetReader& r) {
    const std::uint8_t kind = r.u8();
    if (kind > 2) {
        throw retroeng::net::NetReadException("bad level update kind");
    }

    LevelUpdate update;
    update.whole = kind != 0;
    update.reset = kind == 2;
    update.signature = r.i32();
    const int n = r.u16();
    update.records.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        beh::LevelNetRecord row;
        row.offset = r.i32();
        row.state = r.u8();
        row.act = r.u8();
        row.link = r.i32();
        row.flags = static_cast<beh::NetRecordFlags>(r.u16());
        if (row.has(beh::NetRecordFlags::HasHp)) {
            row.hp = finite_or_throw(r.f32());
        }
        if (row.has(beh::NetRecordFlags::Wreck)) {
            row.stage = r.u8();
            row.accum = finite_or_throw(r.f32());
        }
        if (row.has(beh::NetRecordFlags::Mover)) {
            row.progress = finite_or_throw(r.f32());
            row.dir = static_cast<std::int8_t>(r.u8()) < 0 ? -1 : 1;
            row.running = r.boolean();
        }
        if (row.has(beh::NetRecordFlags::Light)) {
            row.light_enable = r.i32();
            row.light_intensity = r.i32();
        }
        if (row.offset < 0) {
            throw retroeng::net::NetReadException("negative record offset");
        }
        update.records[static_cast<std::size_t>(i)] = row;
    }

    const int f = r.u16();
    update.fired.resize(static_cast<std::size_t>(f));
    for (int i = 0; i < f; ++i) {
        update.fired[static_cast<std::size_t>(i)] = r.i32();
    }
    return update;
}

// ---- the server's level ----

DmLevelServer::DmLevelServer(
    beh::LevelBehaviour& behaviour,
    std::function<void(const beh::BehaviourSnapshot&)> reset)
    : behaviour_(&behaviour) {
    behaviour_->set_role(beh::LevelRole::Server);
    behaviour_->local_actor = DmServer::host_id;
    start_state_ = behaviour_->snapshot();
    if (reset) {
        reset_ = std::move(reset);
    } else {
        reset_ = [this](const beh::BehaviourSnapshot& s) {
            behaviour_->reset_to(s);
        };
    }
    signature_ = behaviour_->map_signature();
    offsets_ = behaviour_->records();
    for (const int off : offsets_) {
        const beh::LevelNetRecord row = behaviour_->capture(off);
        start_[off] = row;
        sent_[off] = row;
    }
    behaviour_->take_fired();
}

LevelUpdate DmLevelServer::overlay() const {
    LevelUpdate update;
    update.whole = true;
    update.signature = signature_;
    for (const int off : offsets_) {
        const beh::LevelNetRecord now = behaviour_->capture(off);
        if (now != start_.at(off)) {
            update.records.push_back(now);
        }
    }
    return update;
}

std::optional<LevelUpdate> DmLevelServer::delta() {
    LevelUpdate update;
    update.whole = false;
    update.signature = signature_;
    for (const int off : offsets_) {
        const beh::LevelNetRecord now = behaviour_->capture(off);
        if (!now.same_as(sent_.at(off))) {
            sent_[off] = now;
            update.records.push_back(now);
        }
    }

    update.fired = behaviour_->take_fired();
    if (update.records.empty() && update.fired.empty()) {
        return std::nullopt;
    }
    return update;
}

bool DmLevelServer::client_use(DmServer& server, int id, const Vec3& eye,
                               int aimed) {
    if (!server.is_alive(id) || !DmProtocol::sane_pos(eye) ||
        !server.gate(id, DmProtocol::Limit::Trigger)) {
        return false;
    }

    const auto found = server.players().find(id);
    if (found == server.players().end()) {
        return false;
    }
    const Vec3 known = found->second.position;
    if ((eye - known).length() > trigger_reach) {
        return false;
    }

    if (aimed >= 0) {
        Vec3 at;
        if (!behaviour_->try_position_of(aimed, at) ||
            (at - known).length() > trigger_reach) {
            aimed = -1;
        }
    }

    ++intents_run_;
    return behaviour_->remote_use(eye, aimed);
}

bool DmLevelServer::client_hit(DmServer& server, int id, int off,
                               float damage) {
    const auto found = server.players().find(id);
    if (found == server.players().end() || !std::isfinite(damage) ||
        damage <= 0.0f || !server.gate(id, DmProtocol::Limit::Trigger)) {
        return false;
    }

    const DmPlayer& p = found->second;
    if (!p.alive && !server.in_shot_grace(id)) {
        return false;
    }

    Vec3 at;
    if (!behaviour_->try_position_of(off, at) ||
        (at - p.position).length() > DmProtocol::max_hit_range ||
        !behaviour_->is_damageable(off)) {
        return false;
    }

    ++intents_run_;
    behaviour_->run_as(id, [&] {
        behaviour_->hit(off, std::min(damage, DmProtocol::max_hit_damage));
    });
    return true;
}

LevelUpdate DmLevelServer::reset() {
    reset_(start_state_);
    awake_.clear();
    behaviour_->take_fired();

    LevelUpdate update;
    update.whole = true;
    update.reset = true;
    update.signature = signature_;
    for (const int off : offsets_) {
        const beh::LevelNetRecord now = behaviour_->capture(off);
        sent_[off] = now;
        if (now != start_.at(off)) {
            update.records.push_back(now);
        }
    }
    return update;
}

std::vector<DmLevelServer::Struck> DmLevelServer::blast(
    DmServer& server, int source, const Vec3& at, float strength,
    std::function<bool(const Vec3&, const Vec3&)> clear) {
    const int culprit = behaviour_->breaker_of(source);
    const float reach = Blast::reach(strength);
    std::vector<Struck> struck;

    std::vector<int> ids;
    ids.reserve(server.players().size());
    for (const auto& entry : server.players()) {
        ids.push_back(entry.first);
    }

    for (const int id : ids) {
        const auto found = server.players().find(id);
        if (found == server.players().end() || !found->second.alive) {
            continue;
        }

        const DmPlayer& p = found->second;
        Vec3 centre;
        if (const DmVehicle* vehicle = server.vehicle_of(id)) {
            centre = p.position + Vec3{0.0f, DmAvatar::vehicle_radius(vehicle->kind), 0.0f};
        } else {
            centre = p.position + Vec3{0.0f, DmAvatar::height / 2.0f, 0.0f};
        }

        const float distance = (centre - at).length();
        const float points =
            distance <= reach ? Blast::damage(strength, distance)
                              : 0.0f;
        if (points <= 0.0f || (clear && !clear(at, centre))) {
            continue;
        }

        if (server.hit(p.id, points, culprit, DmProtocol::level_blast_weapon)) {
            struck.push_back(Struck{p.id, points});
        }
    }

    return struck;
}

void DmLevelServer::sweep(DmServer& server) {
    for (const auto& entry : server.players()) {
        const DmPlayer& p = entry.second;
        if (p.id == DmServer::host_id) {
            continue;
        }

        const Vec3 eye =
            p.position + Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
        if (!p.alive) {
            awake_.erase(p.id);
            continue;
        }

        if (awake_.insert(p.id).second) {
            behaviour_->arm_body(p.id, eye);
        } else {
            behaviour_->body_prox(p.id, eye);
        }
    }

    std::vector<int> gone;
    for (const int id : awake_) {
        if (server.players().count(id) == 0) {
            gone.push_back(id);
        }
    }
    for (const int id : gone) {
        awake_.erase(id);
        behaviour_->forget_body(id);
    }
}

// ---- the client's level ----

DmLevelClient::DmLevelClient(
    beh::LevelBehaviour& behaviour,
    std::function<void(const beh::LevelIntent&)> send,
    std::function<void(const beh::BehaviourSnapshot&)> reset)
    : behaviour_(&behaviour) {
    signature_ = behaviour_->map_signature();
    start_state_ = behaviour_->snapshot();
    if (reset) {
        reset_ = std::move(reset);
    } else {
        reset_ = [this](const beh::BehaviourSnapshot& s) {
            behaviour_->reset_to(s);
        };
    }
    for (const int off : behaviour_->records()) {
        start_[off] = behaviour_->capture(off);
    }

    behaviour_->set_role(beh::LevelRole::Client);
    behaviour_->intent = std::move(send);
}

LevelUpdate DmLevelClient::overlay() const {
    LevelUpdate update;
    update.whole = true;
    update.signature = signature_;
    for (const auto& [off, start] : start_) {
        const beh::LevelNetRecord now = behaviour_->capture(off);
        if (now != start) {
            update.records.push_back(now);
        }
    }
    return update;
}

bool DmLevelClient::apply(const LevelUpdate& update) {
    if (!in_step_) {
        return false;
    }

    if (update.signature != signature_) {
        in_step_ = false;
        return false;
    }

    if (update.reset) {
        reset_(start_state_);
        ++resets_;
    }

    for (const beh::LevelNetRecord& row : update.records) {
        // A joiner's overlay is the state it walks into, not news: no blasts
        // for the crates broken before it came, no stage bangs.
        behaviour_->apply_net(row, !update.whole);
        ++applied_;
    }

    for (const int off : update.fired) {
        behaviour_->present_fire(off);
    }
    return true;
}

}  // namespace skynet::net
