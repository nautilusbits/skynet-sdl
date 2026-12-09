// Port of SkyNet.Game/Net/DmClient.cs.

#include "net/dm_client.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "net/dm_avatar_table.h"

namespace skynet::net {

namespace net = retroeng::net;

namespace {

std::string disconnect_text(net::DisconnectCause cause) {
    switch (cause) {
        case net::DisconnectCause::ConnectionFailed:
            return "Could not reach the server.";
        case net::DisconnectCause::Rejected:
            return "The server turned the connection down.";
        case net::DisconnectCause::Timeout:
            return "The server stopped answering.";
        case net::DisconnectCause::Local:
            return "Left the game.";
        default:
            return "The server closed the game.";
    }
}

}  // namespace

DmClient::DmClient(net::NetEndpoint& endpoint, std::string_view name,
                   DmClass cls, std::optional<std::string> password,
                   int avatar)
    : endpoint_(endpoint), cls_(cls) {
    endpoint_.handler_failed = [](std::uint8_t id, int peer,
                                  std::exception_ptr error) {
        (void)error;
        retroeng::Log::warn(
            "Net", "message " + std::to_string(id) + " from peer " +
                       std::to_string(peer) + " dropped");
    };
    const std::string clean = DmProtocol::clean_text(name, DmProtocol::max_name_length);
    name_ = clean.empty() ? "PLAYER" : clean;
    avatar_ = DmAvatarTable::resolve(avatar, cls_);

    endpoint_.connected = [this](int peer) {
        (void)peer;
        DmProtocol::write_hello(w_, cls_, name_, avatar_);
        send(w_, net::Channel::Reliable);
    };
    endpoint_.disconnected = [this](int peer, net::DisconnectCause cause,
                                    const std::string& reason) {
        (void)peer;
        on_disconnected(cause, reason);
    };

    endpoint_.on(DmMsg::welcome,
                 [this](int peer, net::NetReader& r) {
                     (void)peer;
                     on_welcome(r);
                 });
    endpoint_.on(DmMsg::challenge, [this, password](int peer, net::NetReader& r) {
        (void)peer;
        const net::ByteSpan nonce = r.bytes(DmProtocol::nonce_length);
        const bool has = password.has_value() && !password->empty();
        w_.begin(DmMsg::auth).boolean(has);
        if (has) {
            const auto key = DmProtocol::password_key(*password);
            const auto proof = DmProtocol::password_proof(
                formats::ByteSpan{key.data(), key.size()},
                formats::ByteSpan{nonce.data, nonce.size});
            w_.bytes(net::ByteSpan{proof.data(), proof.size()});
        }

        send(w_, net::Channel::Reliable);
    });
    endpoint_.on(DmMsg::player_add, [this](int peer, net::NetReader& r) {
        (void)peer;
        const DmPlayer p = DmProtocol::read_player(r);
        players_[p.id] = p;
        if (player_joined) {
            player_joined(p.id);
        }
    });
    endpoint_.on(DmMsg::player_remove, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int id = r.i32();
        if (players_.erase(id) != 0) {
            if (player_left) {
                player_left(id);
            }
        }
    });
    endpoint_.on(DmMsg::pose_of, [this](int peer, net::NetReader& r) {
        (void)peer;
        on_pose(r);
    });
    endpoint_.on(DmMsg::fire_of, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int id = r.i32();
        const int weapon = r.i32();
        const Vec3 from = r.vec3();
        const Vec3 dir = r.vec3();
        if (const auto found = players_.find(id); found != players_.end()) {
            found->second.weapon = weapon;
        }

        if (fired) {
            fired(id, weapon, from, dir);
        }
    });
    endpoint_.on(DmMsg::health, [this](int peer, net::NetReader& r) {
        (void)peer;
        const float hp = r.f32();
        const float armour = r.f32();
        const int attacker = r.i32();
        if (const auto found = players_.find(local_id_); found != players_.end()) {
            found->second.health = hp;
            found->second.armour = armour;
        }

        if (local_health_changed) {
            local_health_changed(hp, armour, attacker);
        }
    });
    endpoint_.on(DmMsg::died, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int victim = r.i32();
        const int killer = r.i32();
        const int weapon = r.i32();
        DmProtocol::read_scores(r, players_);
        if (const auto found = players_.find(victim); found != players_.end()) {
            found->second.alive = false;
            found->second.health = 0.0f;
        }

        if (died) {
            died(victim, killer, weapon);
        }
    });
    endpoint_.on(DmMsg::respawn, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int id = r.i32();
        const DmSpawn sp{r.vec3(), r.f32()};
        if (const auto found = players_.find(id); found != players_.end()) {
            DmPlayer& p = found->second;
            p.alive = true;
            p.health = DmProtocol::dos_health;
            p.armour = 0.0f;
            p.position = sp.feet;
            p.yaw = sp.yaw;
        }

        if (respawned) {
            respawned(id, sp);
        }
    });
    endpoint_.on(DmMsg::pickup_taken, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int key = r.i32();
        const int by = r.i32();
        if (const auto found = pickups_.find(key); found != pickups_.end()) {
            found->second.taken = true;
        }

        if (pickup_taken) {
            pickup_taken(key, by);
        }
    });
    endpoint_.on(DmMsg::pickup_spawn, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int key = r.i32();
        if (const auto found = pickups_.find(key); found != pickups_.end()) {
            found->second.taken = false;
        }

        if (pickup_spawned) {
            pickup_spawned(key);
        }
    });
    endpoint_.on(DmMsg::pickup_add, [this](int peer, net::NetReader& r) {
        (void)peer;
        const DmPickup p = DmProtocol::read_pickup(r);
        pickups_[p.key] = p;
        if (pickup_spawned) {
            pickup_spawned(p.key);
        }
    });
    endpoint_.on(DmMsg::chat_of, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int from = r.i32();
        const std::string text = DmProtocol::clean_text(
            r.str(DmProtocol::max_chat_length * 4),
            DmProtocol::max_chat_length);
        if (chat_received) {
            chat_received(from, text);
        }
    });
    endpoint_.on(DmMsg::time, [this](int peer, net::NetReader& r) {
        (void)peer;
        time_left_ = static_cast<double>(r.i32());
        if (time_changed) {
            time_changed(static_cast<int>(time_left_));
        }
    });
    endpoint_.on(DmMsg::match_over, [this](int peer, net::NetReader& r) {
        (void)peer;
        const std::string reason = r.str(256);
        DmProtocol::read_scores(r, players_);
        match_running_ = false;
        if (match_over) {
            match_over(reason);
        }
    });
    endpoint_.on(DmMsg::restart, [this](int peer, net::NetReader& r) {
        (void)peer;
        (void)r;
        match_running_ = true;
        for (auto& [id, p] : players_) {
            (void)id;
            p.frags = 0;
            p.deaths = 0;
            p.points = 0;
        }

        std::vector<int> drops;
        for (const auto& [key, p] : pickups_) {
            if (p.drop) {
                drops.push_back(key);
            }
        }
        for (const int key : drops) {
            pickups_.erase(key);
        }

        for (auto& [key, p] : pickups_) {
            (void)key;
            p.taken = false;
        }

        if (restarted) {
            restarted();
        }
    });
    endpoint_.on(DmMsg::class_of, [this](int peer, net::NetReader& r) {
        (void)peer;
        const int id = r.i32();
        const auto cls = static_cast<DmClass>(r.u8() & 1u);
        const int avatar = DmAvatarTable::from_wire(r.u8(), cls);
        if (const auto found = players_.find(id); found != players_.end()) {
            found->second.cls = cls;
            found->second.avatar = avatar;
        }

        if (class_changed) {
            class_changed(id, cls);
        }
    });
    endpoint_.on(DmMsg::level_state, [this](int peer, net::NetReader& r) {
        (void)peer;
        const LevelUpdate update = LevelUpdate::read(r);
        if (level_state) {
            level_state(update);
        }
    });
    endpoint_.on(DmMsg::vehicle_state, [this](int peer, net::NetReader& r) {
        (void)peer;
        const auto why = static_cast<DmVehicleEvent>(r.u8());
        const DmVehicle v = DmProtocol::read_vehicle(r);
        vehicles_[v.key] = v;
        if (vehicle_changed) {
            vehicle_changed(v, why);
        }
    });
}

void DmClient::update(double dt) {
    endpoint_.poll();
    if (match_running_ && time_left_ > 0.0) {
        time_left_ = std::max(time_left_ - dt, 0.0);
    }
}

void DmClient::report_level_ready() {
    send(w_.begin(DmMsg::level_ready), net::Channel::Reliable);
}

void DmClient::send_pose(const Vec3& pos, float yaw, float pitch, int flags,
                         double dt, float car_yaw) {
    pose_accum_ += dt;
    if (!active_ || pose_accum_ < 1.0 / DmProtocol::pose_hz) {
        return;
    }

    pose_accum_ = 0.0;
    if (const auto found = players_.find(local_id_); found != players_.end()) {
        found->second.position = pos;
    }

    send(w_.begin(DmMsg::pose)
             .vec3(pos)
             .f32(yaw)
             .f32(pitch)
             .i32(flags)
             .f32(std::isfinite(car_yaw) ? car_yaw : yaw),
         net::Channel::Unreliable);
}

void DmClient::request_vehicle(int key) {
    if (!active_) {
        return;
    }
    const auto found = vehicles_.find(key);
    if (found != vehicles_.end() && found->second.driver == 0 &&
        !found->second.wrecked) {
        send(w_.begin(DmMsg::vehicle_enter).i32(key), net::Channel::Reliable);
    }
}

void DmClient::leave_vehicle(const Vec3& pos, float yaw) {
    if (active_) {
        send(w_.begin(DmMsg::vehicle_leave).vec3(pos).f32(yaw),
             net::Channel::Reliable);
    }
}

void DmClient::send_fire(int weapon, const Vec3& from, const Vec3& dir) {
    send(w_.begin(DmMsg::fire).i32(weapon).vec3(from).vec3(dir),
         net::Channel::Reliable);
}

void DmClient::send_hit(int victim, float damage, int weapon) {
    if (std::isfinite(damage) && damage > 0.0f) {
        send(w_.begin(DmMsg::hit).i32(victim).f32(damage).i32(weapon),
             net::Channel::Reliable);
    }
}

void DmClient::request_pickup(int key) {
    const auto found = pickups_.find(key);
    if (found != pickups_.end() && !found->second.taken) {
        send(w_.begin(DmMsg::pickup).i32(key), net::Channel::Reliable);
    }
}

void DmClient::send_chat(std::string_view text) {
    const std::string clean =
        DmProtocol::clean_text(text, DmProtocol::max_chat_length);
    if (!clean.empty()) {
        send(w_.begin(DmMsg::chat).str(clean, DmProtocol::max_chat_length * 4),
             net::Channel::Reliable);
    }
}

void DmClient::set_class(DmClass cls, int avatar) {
    avatar_ = DmAvatarTable::resolve(avatar != 0 ? avatar : avatar_, cls);
    cls_ = cls;
    send(w_.begin(DmMsg::set_class)
             .u8(static_cast<std::uint8_t>(cls))
             .u8(DmAvatarTable::to_wire(avatar_)),
         net::Channel::Reliable);
}

void DmClient::send_level_intent(const behaviour::LevelIntent& i) {
    if (active_) {
        send(w_.begin(DmMsg::level_intent)
                 .u8(static_cast<std::uint8_t>(i.kind))
                 .i32(i.record)
                 .vec3(i.eye)
                 .f32(i.damage),
             net::Channel::Reliable);
    }
}

void DmClient::leave() {
    endpoint_.disconnect(net::NetTransport::server_peer, "");
}

void DmClient::dispose() {
    endpoint_.dispose();
}

void DmClient::send(net::NetWriter& w, net::Channel ch) {
    endpoint_.send(net::NetTransport::server_peer, w, ch);
}

void DmClient::on_disconnected(net::DisconnectCause cause,
                               const std::string& reason) {
    active_ = false;
    if (disconnected) {
        disconnected(reason.empty() ? disconnect_text(cause) : reason);
    }
}

void DmClient::on_welcome(net::NetReader& r) {
    local_id_ = r.i32();
    settings_ = DmProtocol::read_settings(r);
    players_.clear();
    int n = r.u16();
    for (int i = 0; i < n; ++i) {
        const DmPlayer p = DmProtocol::read_player(r);
        players_[p.id] = p;
    }

    pickups_.clear();
    n = r.u16();
    for (int i = 0; i < n; ++i) {
        const DmPickup p = DmProtocol::read_pickup(r);
        pickups_[p.key] = p;
    }

    time_left_ = static_cast<double>(r.i32());
    match_running_ = r.boolean();
    vehicles_.clear();
    n = r.u16();
    for (int i = 0; i < n; ++i) {
        const DmVehicle v = DmProtocol::read_vehicle(r);
        vehicles_[v.key] = v;
    }

    active_ = true;
    if (welcomed) {
        welcomed();
    }
}

void DmClient::on_pose(net::NetReader& r) {
    const int id = r.i32();
    const Vec3 pos = r.vec3();
    const float yaw = r.f32();
    const float pitch = r.f32();
    const int flags = r.i32();
    const float car_yaw = r.f32();
    if (const auto found = players_.find(id); found != players_.end()) {
        found->second.position = pos;
        found->second.yaw = yaw;
        found->second.pitch = pitch;
    }

    if (pose_received) {
        pose_received(id, pos, yaw, pitch, flags, car_yaw);
    }
}

}  // namespace skynet::net
