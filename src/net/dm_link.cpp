#include "net/dm_link.h"

#include <cstdint>
#include <string>
#include <utility>

#include "net/dm_client.h"
#include "net/dm_events.h"
#include "net/dm_host.h"
#include "net/dm_server.h"
#include "retroeng/core/log.h"
#include "retroeng/net/net_endpoint.h"

namespace skynet::net {

using retroeng::Vec3;
using retroeng::net::ByteSpan;
using retroeng::net::Channel;
using retroeng::net::NetEndpoint;

DmLink::DmLink(std::unique_ptr<NetEndpoint> endpoint,
               std::unique_ptr<DmServer> server, std::unique_ptr<DmHost> host)
    : endpoint_(std::move(endpoint)),
      server_(std::move(server)),
      host_(std::move(host)) {}

DmLink::DmLink(std::unique_ptr<NetEndpoint> endpoint,
               std::unique_ptr<DmClient> client)
    : endpoint_(std::move(endpoint)), client_(std::move(client)) {}

DmLink::~DmLink() = default;

void DmLink::wire(DmEvents& events) {
    if (host_ != nullptr) {
        wire_host(events);
        wire_server(events);
    } else {
        wire_client(events);
    }
}

void DmLink::wire_host(DmEvents& events) {
    host_->pose_received = [&events](int id, const Vec3& pos, float yaw,
                                     float pitch, int flags, float car_yaw) {
        events.on_pose(id, pos, yaw, pitch, flags, car_yaw);
    };
    host_->fired = [&events](int id, int weapon, const Vec3& from,
                             const Vec3& dir) {
        events.on_fired(id, weapon, from, dir);
    };
    host_->local_health_changed = [&events](float health, float armour,
                                            int attacker) {
        events.on_local_health(health, armour, attacker);
    };
    host_->local_respawned = [this, &events](const DmSpawn& spawn) {
        events.on_respawned(local_id(), spawn);
    };
    host_->chat_received = [&events](int from, const std::string& text) {
        events.on_chat(from, text);
    };
    auto previous_log = host_->log;
    host_->log = [previous_log](const std::string& line) {
        if (previous_log) {
            previous_log(line);
        }
        retroeng::Log::info("Net", line);
    };
    host_->tap = [&events](const std::vector<std::uint8_t>& bytes) {
        events.on_message(bytes.data(), bytes.size());
    };
}

void DmLink::wire_server(DmEvents& events) {
    DmServer* server = &host_->server();

    // The host's own senders went in first (DmHost::wire); these go behind
    // them, as C#'s multicast events did.
    auto player_added = server->player_added;
    server->player_added = [&events, player_added](const DmPlayer& player) {
        if (player_added) {
            player_added(player);
        }
        events.on_joined(player.id);
    };

    auto player_removed = server->player_removed;
    server->player_removed = [&events, player_removed](int id) {
        if (player_removed) {
            player_removed(id);
        }
        events.on_left(id);
    };

    auto respawned = server->respawned;
    server->respawned = [this, &events, respawned](int id,
                                                   const DmSpawn& spawn) {
        if (respawned) {
            respawned(id, spawn);
        }
        if (id != local_id()) {
            events.on_respawned(id, spawn);
        }
    };

    auto died = server->died;
    server->died = [&events, died](int victim, int killer, int weapon) {
        if (died) {
            died(victim, killer, weapon);
        }
        events.on_died(victim, killer, weapon);
    };

    auto pickup_taken = server->pickup_taken;
    server->pickup_taken = [&events, pickup_taken](int key, int by) {
        if (pickup_taken) {
            pickup_taken(key, by);
        }
        events.on_pickup_taken(key, by);
    };

    auto pickup_spawned = server->pickup_spawned;
    server->pickup_spawned = [&events, pickup_spawned](int key) {
        if (pickup_spawned) {
            pickup_spawned(key);
        }
        events.on_items_changed();
    };

    auto pickup_added = server->pickup_added;
    server->pickup_added = [&events, pickup_added](const DmPickup& pickup) {
        if (pickup_added) {
            pickup_added(pickup);
        }
        events.on_items_changed();
    };

    auto match_over = server->match_over;
    server->match_over = [&events, match_over](const std::string& reason) {
        if (match_over) {
            match_over(reason);
        }
        events.on_match_over(reason);
    };

    auto restarted = server->restarted;
    server->restarted = [&events, restarted]() {
        if (restarted) {
            restarted();
        }
        events.on_restarted();
    };

    auto class_changed = server->class_changed;
    server->class_changed = [&events, class_changed](int id, DmClass cls) {
        if (class_changed) {
            class_changed(id, cls);
        }
        events.on_class_changed(id, cls);
    };

    auto vehicle_changed = server->vehicle_changed;
    server->vehicle_changed = [&events, vehicle_changed](
                                  const DmVehicle& vehicle,
                                  DmVehicleEvent why) {
        if (vehicle_changed) {
            vehicle_changed(vehicle, why);
        }
        events.on_vehicle(vehicle, why);
    };
}

void DmLink::wire_client(DmEvents& events) {
    client_->welcomed = [&events]() { events.on_welcome(); };
    client_->disconnected = [&events](const std::string& reason) {
        events.on_disconnected(reason);
    };
    client_->player_joined = [&events](int id) { events.on_joined(id); };
    client_->player_left = [&events](int id) { events.on_left(id); };
    client_->pose_received = [&events](int id, const Vec3& pos, float yaw,
                                    float pitch, int flags, float car_yaw) {
        events.on_pose(id, pos, yaw, pitch, flags, car_yaw);
    };
    client_->fired = [&events](int id, int weapon, const Vec3& from,
                            const Vec3& dir) {
        events.on_fired(id, weapon, from, dir);
    };
    client_->local_health_changed = [&events](float health, float armour,
                                           int attacker) {
        events.on_local_health(health, armour, attacker);
    };
    client_->died = [&events](int victim, int killer, int weapon) {
        events.on_died(victim, killer, weapon);
    };
    client_->respawned = [&events](int id, const DmSpawn& spawn) {
        events.on_respawned(id, spawn);
    };
    client_->pickup_taken = [&events](int key, int by) {
        events.on_pickup_taken(key, by);
    };
    client_->pickup_spawned = [&events](int key) {
        (void)key;
        events.on_items_changed();
    };
    client_->match_over = [&events](const std::string& reason) {
        events.on_match_over(reason);
    };
    client_->restarted = [&events]() { events.on_restarted(); };
    client_->class_changed = [&events](int id, DmClass cls) {
        events.on_class_changed(id, cls);
    };
    client_->chat_received = [&events](int from, const std::string& text) {
        events.on_chat(from, text);
    };
    client_->level_state = [&events](const LevelUpdate& update) {
        events.on_level_state(update);
    };
    client_->vehicle_changed = [&events](const DmVehicle& vehicle,
                                      DmVehicleEvent why) {
        events.on_vehicle(vehicle, why);
    };
    client_->endpoint().tap = [&events](int peer, ByteSpan data,
                                        Channel channel) {
        (void)peer;
        (void)channel;
        events.on_message(data.data, data.size);
    };
}

void DmLink::update(double seconds) {
    if (host_ != nullptr) {
        host_->update(seconds);
    } else {
        client_->update(seconds);
    }
}

void DmLink::close() {
    if (host_ != nullptr) {
        host_->shutdown();
        host_->update(0.0);
        host_->dispose();
    } else {
        client_->leave();
        client_->update(0.0);
        client_->dispose();
    }
}

int DmLink::local_id() const {
    return host_ != nullptr ? host_->local_id() : client_->local_id();
}

const std::map<int, DmPlayer>& DmLink::players() const {
    return host_ != nullptr ? host_->server().players() : client_->players();
}

const std::map<int, DmPickup>& DmLink::pickups() const {
    return host_ != nullptr ? host_->server().pickups() : client_->pickups();
}

const std::map<int, DmVehicle>& DmLink::vehicles() const {
    return host_ != nullptr ? host_->server().vehicles() : client_->vehicles();
}

std::vector<DmVehicle> DmLink::vehicle_list() const {
    std::vector<DmVehicle> list;
    for (const auto& [key, vehicle] : vehicles()) {
        (void)key;
        list.push_back(vehicle);
    }
    return list;
}

const DmSettings& DmLink::settings() const {
    if (host_ != nullptr) {
        return host_->server().settings();
    }
    if (client_->settings()) {
        return *client_->settings();
    }
    return settings_fallback_;
}

double DmLink::time_left() const {
    return host_ != nullptr ? host_->server().time_left()
                            : client_->time_left();
}

bool DmLink::match_running() const {
    return host_ != nullptr ? host_->server().match_running()
                            : client_->match_running();
}

DmClass DmLink::local_class() const {
    const auto found = players().find(local_id());
    return found != players().end() ? found->second.cls : DmClass::Human;
}

// ---- what this machine's player does ----

void DmLink::send_pose(const Vec3& pos, float yaw, float pitch, int flags,
                       float seconds, float car_yaw) {
    if (host_ != nullptr) {
        host_->send_pose(pos, yaw, pitch, flags, seconds, car_yaw);
    } else {
        client_->send_pose(pos, yaw, pitch, flags, seconds, car_yaw);
    }
}

void DmLink::send_fire(int weapon, const Vec3& from, const Vec3& dir) {
    if (host_ != nullptr) {
        host_->send_fire(weapon, from, dir);
    } else {
        client_->send_fire(weapon, from, dir);
    }
}

void DmLink::hit(int victim, float points, int weapon) {
    if (host_ != nullptr) {
        host_->hit(victim, points, weapon);
    } else {
        client_->send_hit(victim, points, weapon);
    }
}

void DmLink::self_hit(float points, int weapon) {
    if (host_ != nullptr) {
        host_->hit(local_id(), points, weapon, local_id());
    } else {
        client_->send_hit(local_id(), points, weapon);
    }
}

void DmLink::send_chat(std::string_view text) {
    if (host_ != nullptr) {
        host_->send_chat(text);
    } else {
        client_->send_chat(text);
    }
}

void DmLink::request_pickup(int key) {
    if (host_ != nullptr) {
        host_->request_pickup(key);
    } else {
        client_->request_pickup(key);
    }
}

void DmLink::request_vehicle(int key) {
    if (host_ != nullptr) {
        host_->request_vehicle(key);
    } else {
        client_->request_vehicle(key);
    }
}

void DmLink::leave_vehicle(const Vec3& at, float yaw) {
    if (host_ != nullptr) {
        host_->leave_vehicle(at, yaw);
    } else {
        client_->leave_vehicle(at, yaw);
    }
}

void DmLink::set_class(DmClass cls) {
    if (host_ != nullptr) {
        host_->server().client_set_class(local_id(), cls);
    } else {
        client_->set_class(cls);
    }
}

bool DmLink::restart() {
    if (host_ == nullptr) {
        return false;
    }
    host_->server().restart();
    return true;
}

}  // namespace skynet::net
