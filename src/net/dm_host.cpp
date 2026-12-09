// Port of SkyNet.Game/Net/DmHost.cs.

#include "net/dm_host.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "net/dm_avatar_table.h"
#include "net/dm_bots.h"

namespace skynet::net {

namespace net = retroeng::net;
namespace master = retroeng::net::master;

namespace {

retroeng::net::ByteSpan magic_span() {
    const std::string_view text = DmProtocol::discovery_magic;
    return net::ByteSpan{reinterpret_cast<const std::uint8_t*>(text.data()),
                         text.size()};
}

std::string idle_kick_reason(double seconds) {
    char text[64];
    std::snprintf(text, sizeof(text), "Idle for %.0f seconds.", seconds);
    return text;
}

}  // namespace

DmHost::DmHost(net::NetEndpoint& endpoint, DmServer& server,
               std::optional<std::string> local_name, DmClass local_class,
               int local_avatar)
    : endpoint_(endpoint), server_(&server), dedicated_(!local_name.has_value()) {
    endpoint_.handler_failed = [](std::uint8_t id, int peer,
                                  std::exception_ptr error) {
        (void)error;
        retroeng::Log::warn(
            "Net", "message " + std::to_string(id) + " from peer " +
                       std::to_string(peer) + " dropped");
    };
    endpoint_.connected = [this](int peer) { on_connected(peer); };
    endpoint_.disconnected =
        [this](int peer, net::DisconnectCause cause, const std::string& reason) {
            on_disconnected(peer, cause, reason);
        };
    endpoint_.on(DmMsg::hello,
                 [this](int peer, net::NetReader& r) { on_hello(peer, r); });
    endpoint_.on(DmMsg::auth,
                 [this](int peer, net::NetReader& r) { on_auth(peer, r); });
    endpoint_.on(DmMsg::level_ready, [this](int peer, net::NetReader& r) {
        (void)r;
        if (const auto id = admitted(peer)) {
            server_->level_ready(*id);
        }
    });
    endpoint_.on(DmMsg::pose,
                 [this](int peer, net::NetReader& r) { on_pose(peer, r); });
    endpoint_.on(DmMsg::fire,
                 [this](int peer, net::NetReader& r) { on_fire(peer, r); });
    endpoint_.on(DmMsg::hit,
                 [this](int peer, net::NetReader& r) { on_hit(peer, r); });
    endpoint_.on(DmMsg::pickup, [this](int peer, net::NetReader& r) {
        const int key = r.i32();
        if (const auto id = admitted(peer)) {
            server_->client_pickup(*id, key);
        }
    });
    endpoint_.on(DmMsg::chat,
                 [this](int peer, net::NetReader& r) { on_chat(peer, r); });
    endpoint_.on(DmMsg::set_class, [this](int peer, net::NetReader& r) {
        const std::uint8_t c = r.u8();
        const std::uint8_t avatar = r.u8();
        if (const auto id = admitted(peer)) {
            const auto cls = static_cast<DmClass>(c);
            server_->client_set_class(
                *id, cls,
                c > 1 ? 0 : DmAvatarTable::from_wire(avatar, cls));
        }
    });
    endpoint_.on(DmMsg::level_intent, [this](int peer, net::NetReader& r) {
        on_level_intent(peer, r);
    });
    endpoint_.on(DmMsg::vehicle_enter, [this](int peer, net::NetReader& r) {
        const int key = r.i32();
        if (const auto id = admitted(peer, true)) {
            server_->client_enter_vehicle(*id, key);
        }
    });
    endpoint_.on(DmMsg::vehicle_leave, [this](int peer, net::NetReader& r) {
        const Vec3 pos = r.vec3();
        const float yaw = r.f32();
        if (const auto id = admitted(peer, true)) {
            server_->client_leave_vehicle(*id, pos, yaw);
        }
    });

    wire(server);
    if (local_name) {
        server.add_human(DmServer::host_id, *local_name, local_class,
                         local_avatar);
    }
}

void DmHost::wire(DmServer& server) {
    DmServer* s = &server;
    s->player_added = [this](const DmPlayer& p) { send_player_add(p); };
    s->warned = [this](const std::string& line) {
        if (log) {
            log(line);
        }
    };
    s->player_removed = [this](int id) {
        all(w_.begin(DmMsg::player_remove).i32(id), net::Channel::Reliable);
    };
    s->health_changed = [this](int id, int attacker) {
        on_health_changed(id, attacker);
    };
    s->died = [this](int victim, int killer, int weapon) {
        on_died(victim, killer, weapon);
    };
    s->respawned = [this](int id, const DmSpawn& sp) {
        all(w_.begin(DmMsg::respawn).i32(id).vec3(sp.feet).f32(sp.yaw),
            net::Channel::Reliable);
        if (id == DmServer::host_id && local_respawned) {
            local_respawned(sp);
        }
    };
    s->pickup_taken = [this](int key, int by) {
        all(w_.begin(DmMsg::pickup_taken).i32(key).i32(by),
            net::Channel::Reliable);
    };
    s->pickup_spawned = [this](int key) {
        all(w_.begin(DmMsg::pickup_spawn).i32(key), net::Channel::Reliable);
    };
    s->pickup_added = [this](const DmPickup& p) {
        w_.begin(DmMsg::pickup_add);
        DmProtocol::write_pickup(w_, p);
        all(w_, net::Channel::Reliable);
    };
    s->time_changed = [this](int sec) {
        all(w_.begin(DmMsg::time).i32(sec), net::Channel::Unreliable);
    };
    s->match_over = [this, s](const std::string& reason) {
        w_.begin(DmMsg::match_over).str(reason, 256);
        DmProtocol::write_scores(w_, s->players());
        all(w_, net::Channel::Reliable);
    };
    s->restarted = [this]() {
        all(w_.begin(DmMsg::restart), net::Channel::Reliable);
        // NEW ROUND puts the map back as the arena started (the owner's rule):
        // the server's level first, then every client's copy from the reset
        // update.
        if (level != nullptr) {
            level->reset().write(w_);
            all(w_, net::Channel::Reliable);
        }
    };
    s->class_changed = [this, s](int id, DmClass cls) {
        int avatar = DmAvatarTable::for_class(cls);
        if (const auto found = s->players().find(id); found != s->players().end()) {
            avatar = found->second.avatar;
        }
        all(w_.begin(DmMsg::class_of)
                .i32(id)
                .u8(static_cast<std::uint8_t>(cls))
                .u8(DmAvatarTable::to_wire(avatar)),
            net::Channel::Reliable);
    };
    s->vehicle_changed = [this](const DmVehicle& v, DmVehicleEvent why) {
        w_.begin(DmMsg::vehicle_state).u8(static_cast<std::uint8_t>(why));
        DmProtocol::write_vehicle(w_, v);
        all(w_, net::Channel::Reliable);
        if (vehicle_changed) {
            vehicle_changed(v, why);
        }
    };
}

bool DmHost::start_discovery(int discovery_port,
                             const retroeng::net::IpAddress* bind) {
    discovery_ = net::DiscoveryResponder::start(discovery_port, magic_span(),
                                                bind);
    return discovery_ != nullptr;
}

int DmHost::discovery_port() const {
    return discovery_ ? discovery_->local_port() : 0;
}

bool DmHost::start_master(std::string_view master_address,
                          std::string_view game_id,
                          const retroeng::net::IpAddress* bind) {
    auto* udp = dynamic_cast<net::UdpTransport*>(&endpoint_.transport());
    if (udp == nullptr) {
        return false;
    }

    std::string host;
    int port = 0;
    if (!master::protocol::try_parse_address(
            master_address, master::protocol::default_port, host, port)) {
        return false;
    }

    game_id_ = std::string(game_id);
    announcer_ = std::make_unique<master::MasterAnnouncer>(
        *udp, host, port, [this]() { return master_info(); }, bind);
    announcer_->log = [this](const std::string& line) {
        if (log) {
            log(line);
        }
    };
    responder_ =
        std::make_unique<master::InfoResponder>(*udp, [this]() {
            return master_info();
        });
    udp->enable_unconnected(false);
    udp->unconnected = [this](const net::IpEndpoint& from, net::ByteSpan data) {
        if (!announcer_->handle(from, data)) {
            responder_->handle(from, data, clock_);
        }
    };
    return true;
}

master::ServerInfo DmHost::master_info() {
    return DmProtocol::master_info(
        game_id_, server_->settings(), server_->humans(), server_->bot_count(),
        policy.password_key.has_value());
}

void DmHost::update(double dt) {
    clock_ += dt;
    endpoint_.poll();
    if (announcer_) {
        announcer_->poll(clock_);
    }
    server_->update(dt);
    if (bots != nullptr) {
        bots->step(dt);
    }
    send_level();
    if (discovery_) {
        discovery_->poll(server_->now(), [this]() {
            return DmProtocol::discovery_info(
                server_->settings(), server_->humans(), server_->bot_count(),
                port(), policy.password_key.has_value());
        });
    }

    std::vector<std::pair<int, double>> deadlines;
    for (const auto& entry : hello_deadline_) {
        if (server_->now() >= entry.second) {
            deadlines.push_back(entry);
        }
    }
    for (const auto& [peer, deadline] : deadlines) {
        (void)deadline;
        hello_deadline_.erase(peer);
        kick(peer, challenged_.count(peer) != 0
                       ? "No password answer from this client."
                       : "No hello from this client.");
    }

    if (policy.idle_seconds > 0.0) {
        std::vector<std::pair<int, double>> active(active_.begin(),
                                                   active_.end());
        for (const auto& [id, at] : active) {
            if (server_->now() - at >= policy.idle_seconds &&
                server_->players().count(id) != 0) {
                kick(peer_of(id), idle_kick_reason(policy.idle_seconds));
            }
        }
    }
}

std::optional<net::IpEndpoint> DmHost::address_of(int id) const {
    if (id <= DmServer::host_id) {
        return std::nullopt;
    }

    net::IpEndpoint endpoint;
    if (endpoint_.transport().remote_endpoint(peer_of(id), endpoint)) {
        return endpoint;
    }
    return std::nullopt;
}

double DmHost::idle_of(int id) const {
    const auto found = active_.find(id);
    return found == active_.end() ? 0.0 : server_->now() - found->second;
}

bool DmHost::kick_player(int id, const std::string& reason) {
    if (id <= DmServer::host_id || server_->players().count(id) == 0) {
        return false;
    }
    kick(peer_of(id), reason);
    return true;
}

void DmHost::change_arena(DmServer& next, DmLevelServer* new_level) {
    std::vector<DmPlayer> carried;
    for (const auto& [id, p] : server_->players()) {
        if (!p.bot && id > DmServer::host_id) {
            carried.push_back(p);
        }
    }

    std::optional<DmPlayer> local;
    if (!dedicated_) {
        if (const auto found = server_->players().find(DmServer::host_id);
            found != server_->players().end()) {
            local = found->second;
        }
    }

    bots = nullptr;
    level = new_level;
    server_ = &next;
    wire(next);
    if (announcer_) {
        announcer_->changed();
    }
    muted_ = true;
    if (local) {
        next.add_human(DmServer::host_id, local->name, local->cls,
                       local->avatar);
    }
    for (const DmPlayer& p : carried) {
        next.add_human(p.id, p.name, p.cls, p.avatar);
    }
    muted_ = false;

    for (const DmPlayer& p : carried) {
        if (next.players().count(p.id) != 0) {
            active_[p.id] = next.now();
            welcome(peer_of(p.id), p.id);
        } else {
            kick(peer_of(p.id), "The next map has no room for you.");
        }
    }

    if (arena_changed) {
        arena_changed();
    }
}

void DmHost::send_pose(const Vec3& pos, float yaw, float pitch, int flags,
                       double dt, float car_yaw) {
    pose_accum_ += dt;
    if (pose_accum_ < 1.0 / DmProtocol::pose_hz) {
        return;
    }

    pose_accum_ = 0.0;
    pose(local_id(), pos, yaw, pitch, flags, car_yaw);
}

bool DmHost::request_vehicle(int key) {
    return server_->enter_vehicle(local_id(), key);
}

bool DmHost::leave_vehicle(const Vec3& pos, float yaw) {
    return server_->leave_vehicle(local_id(), pos, yaw);
}

void DmHost::bot_pose(int id, const Vec3& pos, float yaw, float pitch,
                      int flags, float car_yaw) {
    pose(id, pos, yaw, pitch, flags, car_yaw);
}

void DmHost::send_fire(int weapon, const Vec3& from, const Vec3& dir) {
    fire(local_id(), weapon, from, dir);
}

void DmHost::bot_fire(int id, int weapon, const Vec3& from, const Vec3& dir) {
    fire(id, weapon, from, dir);
}

void DmHost::send_chat(std::string_view text) {
    const std::string clean =
        DmProtocol::clean_text(text, DmProtocol::max_chat_length);
    if (!clean.empty()) {
        chat(local_id(), clean);
    }
}

void DmHost::report_level_ready() {
    if (!dedicated_) {
        server_->level_ready(local_id());
    }

    std::vector<int> bots_ids;
    for (const auto& [id, p] : server_->players()) {
        if (server_->is_bot(id)) {
            bots_ids.push_back(id);
        }
    }
    for (const int id : bots_ids) {
        server_->level_ready(id);
    }
}

void DmHost::kick(int peer, const std::string& reason) {
    if (log) {
        log("kicking peer " + std::to_string(peer) + ": " + reason);
    }
    hello_deadline_.erase(peer);
    challenged_.erase(peer);
    active_.erase(player_of(peer));
    last_pose_.erase(player_of(peer));
    endpoint_.disconnect(peer, reason);
    if (server_->players().count(player_of(peer)) != 0) {
        server_->remove_player(player_of(peer));
    }
}

void DmHost::shutdown() {
    std::vector<int> ids;
    for (const auto& [id, p] : server_->players()) {
        (void)p;
        if (id > DmServer::host_id) {
            ids.push_back(id);
        }
    }
    for (const int id : ids) {
        endpoint_.disconnect(peer_of(id), "The server closed the game.");
    }

    hello_deadline_.clear();
    challenged_.clear();
}

void DmHost::dispose() {
    discovery_.reset();
    if (announcer_) {
        announcer_->goodbye();
        announcer_.reset();
    }
    responder_.reset();
    endpoint_.dispose();
}

void DmHost::server_chat(std::string_view text) {
    const std::string clean =
        DmProtocol::clean_text(text, DmProtocol::max_chat_length);
    if (!clean.empty()) {
        chat(0, clean);
    }
}

void DmHost::server_chat_to(int id, std::string_view text) {
    const std::string clean =
        DmProtocol::clean_text(text, DmProtocol::max_chat_length);
    if (!clean.empty() && id > DmServer::host_id &&
        server_->players().count(id) != 0) {
        endpoint_.send(peer_of(id),
                       w_.begin(DmMsg::chat_of)
                           .i32(0)
                           .str(clean, DmProtocol::max_chat_length * 4),
                       net::Channel::Reliable);
    }
}

// ---- client messages ----

void DmHost::on_connected(int peer) {
    if (log) {
        log("peer " + std::to_string(peer) + " connected");
    }
    hello_deadline_[peer] = server_->now() + DmProtocol::hello_timeout;
}

void DmHost::on_disconnected(int peer, retroeng::net::DisconnectCause cause,
                             const std::string& reason) {
    (void)reason;
    hello_deadline_.erase(peer);
    challenged_.erase(peer);
    const int id = player_of(peer);
    active_.erase(id);
    last_pose_.erase(id);
    if (const auto found = server_->players().find(id);
        found != server_->players().end()) {
        if (log) {
            log(found->second.name + " left (" +
                std::to_string(static_cast<int>(cause)) + ")");
        }
        server_->remove_player(id);
    }
}

void DmHost::on_hello(int peer, net::NetReader& r) {
    const int id = player_of(peer);
    if (hello_deadline_.count(peer) == 0 ||
        server_->players().count(id) != 0) {
        return;  // a replayed hello: no second admission
    }

    const int version = r.i32();
    if (version != DmProtocol::version) {
        kick(peer, "Version mismatch: the server speaks network protocol " +
                       std::to_string(DmProtocol::version) +
                       ", this game " + std::to_string(version) +
                       ". Both need the same build.");
        return;
    }

    const auto cls = static_cast<DmClass>(r.u8() & 1u);
    const std::string name = r.str(64);
    // Protocol 7: the avatar's index, kept only when it is one of the class's
    // (else its default).
    const int avatar = DmAvatarTable::from_wire(r.u8(), cls);
    if (policy.password_key.has_value()) {
        if (challenged_.count(peer) != 0) {
            return;
        }

        // Protocol 5: prove the password on a fresh nonce; it never travels
        // itself.
        Challenged challenge;
        std::random_device device;
        for (std::uint8_t& byte : challenge.nonce) {
            byte = static_cast<std::uint8_t>(device() & 0xFFu);
        }
        challenge.cls = cls;
        challenge.name = name;
        challenge.avatar = avatar;
        challenged_[peer] = challenge;
        endpoint_.send(peer,
                       w_.begin(DmMsg::challenge).bytes(
                           net::ByteSpan{challenge.nonce.data(),
                                         challenge.nonce.size()}),
                       net::Channel::Reliable);
        return;
    }

    admit(peer, cls, name, avatar);
}

void DmHost::on_auth(int peer, net::NetReader& r) {
    if (!policy.password_key.has_value()) {
        return;
    }

    auto challenged = challenged_.find(peer);
    if (challenged == challenged_.end()) {
        return;
    }
    const Challenged c = challenged->second;
    challenged_.erase(challenged);

    const bool has = r.boolean();
    if (!has) {
        kick(peer, "This server needs a password.");
        return;
    }

    const net::ByteSpan proof = r.bytes(32);
    const auto& key = *policy.password_key;
    if (!DmProtocol::proof_matches(
            formats::ByteSpan{key.data(), key.size()},
            formats::ByteSpan{c.nonce.data(), c.nonce.size()},
            formats::ByteSpan{proof.data, proof.size})) {
        if (log) {
            log("peer " + std::to_string(peer) + " (" +
                DmProtocol::clean_text(c.name, DmProtocol::max_name_length) +
                ") gave a wrong password");
        }
        kick(peer, "Wrong password.");
        return;
    }

    admit(peer, c.cls, c.name, c.avatar);
}

void DmHost::admit(int peer, DmClass cls, const std::string& name,
                   int avatar) {
    const int id = player_of(peer);
    hello_deadline_.erase(peer);
    DmPlayer* p = server_->add_human(id, name, cls, avatar);
    if (p == nullptr) {
        kick(peer, "Server is full.");
        return;
    }

    active_[id] = server_->now();
    welcome(peer, id);
    if (log) {
        std::string line = p->name + " joined as player " + std::to_string(id);
        if (const auto address = address_of(id)) {
            line += " from " + address->address.text();
        }
        log(line);
    }
    if (joined) {
        joined(id);
    }
}

void DmHost::welcome(int peer, int id) {
    DmProtocol::write_welcome(w_, id, server_->settings(), server_->players(),
                              server_->pickups(), server_->time_left(),
                              server_->match_running(),
                              server_->vehicles());
    endpoint_.send(peer, w_, net::Channel::Reliable);

    // Where everyone alive stands now (poses only flow while people move).
    for (const auto& [other_id, other] : server_->players()) {
        if (other_id == id || !other.alive) {
            continue;
        }

        float car_yaw = other.yaw;
        if (const DmVehicle* vehicle = server_->vehicle_of(other_id)) {
            car_yaw = vehicle->yaw;
        }
        endpoint_.send(peer,
                       w_.begin(DmMsg::pose_of)
                           .i32(other_id)
                           .vec3(other.position)
                           .f32(other.yaw)
                           .f32(other.pitch)
                           .i32(server_->server_flags(
                               other_id, DmProtocol::weapon_bits(other.weapon)))
                           .f32(car_yaw),
                       net::Channel::Unreliable);
    }

    // The map as the server has it now: a late joiner walks into the doors
    // already open.
    if (level != nullptr) {
        level->overlay().write(w_);
        endpoint_.send(peer, w_, net::Channel::Reliable);
    }
}

void DmHost::on_pose(int peer, net::NetReader& r) {
    const Vec3 pos = r.vec3();
    const float yaw = r.f32();
    const float pitch = r.f32();
    const int flags = r.i32();
    const float car_yaw = r.f32();
    const auto id = admitted(peer);
    if (!id) {
        return;
    }

    // Moving or turning counts as being there; a pose that stands still does
    // not.
    const auto last = last_pose_.find(*id);
    if (last == last_pose_.end() ||
        (last->second.pos - pos).length_squared() > 4.0f ||
        std::fabs(last->second.yaw - yaw) > 0.01f) {
        active_[*id] = server_->now();
    }

    last_pose_[*id] = LastPose{pos, yaw};
    Vec3 accepted;
    if (server_->client_pose(*id, pos, yaw, pitch, flags, car_yaw, accepted)) {
        pose(*id, accepted, yaw, pitch, flags, car_yaw);
    }
}

void DmHost::on_fire(int peer, net::NetReader& r) {
    const int weapon = r.i32();
    const Vec3 from = r.vec3();
    const Vec3 dir = r.vec3();
    const auto id = admitted(peer, true);
    if (id && server_->client_fire(*id, weapon, from, dir)) {
        fire(*id, weapon, from, dir.normalized());
    }
}

void DmHost::on_hit(int peer, net::NetReader& r) {
    const int victim = r.i32();
    const float damage = r.f32();
    const int weapon = r.i32();
    if (const auto id = admitted(peer, true)) {
        server_->client_hit(*id, victim, damage, weapon);
    }
}

void DmHost::on_chat(int peer, net::NetReader& r) {
    const std::string text = r.str(DmProtocol::max_chat_length * 4);
    const auto id = admitted(peer, true);
    if (id) {
        if (const auto clean = server_->client_chat(*id, text)) {
            chat(*id, *clean);
        }
    }
}

void DmHost::on_level_intent(int peer, net::NetReader& r) {
    const auto kind =
        static_cast<behaviour::LevelIntentKind>(r.u8());
    const int record = r.i32();
    const Vec3 eye = r.vec3();
    const float damage = r.f32();
    if (!admitted(peer, true) || level == nullptr) {
        return;
    }

    switch (kind) {
        case behaviour::LevelIntentKind::Use:
            level->client_use(*server_, player_of(peer), eye, record);
            break;
        case behaviour::LevelIntentKind::Hit:
            level->client_hit(*server_, player_of(peer), record, damage);
            break;
    }
}

void DmHost::send_level() {
    if (level == nullptr) {
        return;
    }

    level->sweep(*server_);
    if (const auto delta = level->delta()) {
        delta->write(w_);
        all(w_, net::Channel::Reliable);
    }
}

std::optional<int> DmHost::admitted(int peer, bool active) {
    const int id = player_of(peer);
    if (server_->players().count(id) == 0) {
        return std::nullopt;
    }

    if (active) {
        active_[id] = server_->now();
    }
    return id;
}

// ---- out ----

void DmHost::pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                  float car_yaw) {
    flags = server_->pose(id, pos, yaw, pitch, flags, car_yaw);
    if (const DmVehicle* vehicle = server_->vehicle_of(id)) {
        car_yaw = vehicle->yaw;
    } else {
        car_yaw = yaw;
    }
    w_.begin(DmMsg::pose_of)
        .i32(id)
        .vec3(pos)
        .f32(yaw)
        .f32(pitch)
        .i32(flags)
        .f32(car_yaw);
    all(w_, net::Channel::Unreliable, id);
    if (id != local_id() && pose_received) {
        pose_received(id, pos, yaw, pitch, flags, car_yaw);
    }
}

void DmHost::fire(int id, int weapon, const Vec3& from, const Vec3& dir) {
    if (const auto found = server_->players().find(id);
        found != server_->players().end()) {
        found->second.weapon = weapon;
        // Heard where the server has the shooter, not where it says.
        if (bots != nullptr) {
            bots->noise(id, found->second.position, NoiseKind::Shot);
        }
    }

    all(w_.begin(DmMsg::fire_of).i32(id).i32(weapon).vec3(from).vec3(dir),
        net::Channel::Reliable, id);
    if (id != local_id() && fired) {
        fired(id, weapon, from, dir);
    }
}

void DmHost::chat(int from, const std::string& text) {
    all(w_.begin(DmMsg::chat_of)
            .i32(from)
            .str(text, DmProtocol::max_chat_length * 4),
        net::Channel::Reliable);
    if (chat_received) {
        chat_received(from, text);
    }
}

void DmHost::send_player_add(const DmPlayer& p) {
    w_.begin(DmMsg::player_add);
    DmProtocol::write_player(w_, p);
    all(w_, net::Channel::Reliable, p.id);
}

void DmHost::on_health_changed(int id, int attacker) {
    const auto found = server_->players().find(id);
    if (found == server_->players().end()) {
        return;
    }
    const DmPlayer& p = found->second;
    if (id == local_id()) {
        if (tap) {
            tap(w_.begin(DmMsg::health)
                    .f32(p.health)
                    .f32(p.armour)
                    .i32(attacker)
                    .to_array());
        }
        if (local_health_changed) {
            local_health_changed(p.health, p.armour, attacker);
        }
    } else if (id > local_id()) {
        endpoint_.send(peer_of(id),
                       w_.begin(DmMsg::health)
                           .f32(p.health)
                           .f32(p.armour)
                           .i32(attacker),
                       net::Channel::Reliable);
    }
}

void DmHost::on_died(int victim, int killer, int weapon) {
    w_.begin(DmMsg::died).i32(victim).i32(killer).i32(weapon);
    DmProtocol::write_scores(w_, server_->players());
    all(w_, net::Channel::Reliable);
    if (const auto found = server_->players().find(victim);
        found != server_->players().end()) {
        if (log) {
            log(found->second.name + " died (killer " +
                std::to_string(killer) + ", weapon " +
                std::to_string(weapon) + ")");
        }
    }
}

void DmHost::all(net::NetWriter& w, net::Channel ch, int except) {
    if (muted_) {
        return;
    }

    if (tap && (except == 0 || except != local_id())) {
        tap(w.to_array());
    }

    for (const auto& [id, p] : server_->players()) {
        (void)p;
        if (id > DmServer::host_id && id != except) {
            endpoint_.send(peer_of(id), w, ch);
        }
    }
}

}  // namespace skynet::net
