#pragma once

// A deathmatch's end of the wire: the host's server, or a client's copy of it,
// behind one face.

#include <map>
#include <memory>
#include <string_view>
#include <vector>

#include "net/dm_protocol.h"
#include "net/dm_state.h"
#include "retroeng/core/math.h"

namespace retroeng::net {
class NetEndpoint;
}

namespace skynet::net {

class DmClient;
class DmEvents;
class DmHost;
class DmServer;

class DmLink {
public:
    DmLink(std::unique_ptr<retroeng::net::NetEndpoint> endpoint,
           std::unique_ptr<DmServer> server, std::unique_ptr<DmHost> host);
    DmLink(std::unique_ptr<retroeng::net::NetEndpoint> endpoint,
           std::unique_ptr<DmClient> client);
    ~DmLink();
    DmLink(const DmLink&) = delete;
    DmLink& operator=(const DmLink&) = delete;

    /// Tells `events`, which must outlive it.
    void wire(DmEvents& events);
    /// One frame of the network (and the server's clock).
    void update(double seconds);
    /// The connections close, everybody told.
    void close();

    bool is_host() const { return host_ != nullptr; }
    /// Null on a client.
    DmHost* host() const { return host_.get(); }
    /// Null on the host.
    DmClient* client() const { return client_.get(); }

    // ---- what the server says ----

    int local_id() const;
    const std::map<int, DmPlayer>& players() const;
    const std::map<int, DmPickup>& pickups() const;
    const std::map<int, DmVehicle>& vehicles() const;
    std::vector<DmVehicle> vehicle_list() const;
    const DmSettings& settings() const;
    double time_left() const;
    bool match_running() const;
    /// The class the server has this machine's player in.
    DmClass local_class() const;

    // ---- what this machine's player does ----

    void send_pose(const retroeng::Vec3& pos, float yaw, float pitch, int flags,
                   float seconds, float car_yaw);
    void send_fire(int weapon, const retroeng::Vec3& from,
                   const retroeng::Vec3& dir);
    void hit(int victim, float points, int weapon);
    void self_hit(float points, int weapon);
    void send_chat(std::string_view text);
    void request_pickup(int key);
    void request_vehicle(int key);
    void leave_vehicle(const retroeng::Vec3& at, float yaw);
    void set_class(DmClass cls);
    /// The host's NEW ROUND. False on a client.
    bool restart();

private:
    void wire_host(DmEvents& events);
    void wire_server(DmEvents& events);
    void wire_client(DmEvents& events);

    // In destruction order: the client and the host, the server, the endpoint.
    std::unique_ptr<retroeng::net::NetEndpoint> endpoint_;
    std::unique_ptr<DmServer> server_;
    std::unique_ptr<DmHost> host_;
    std::unique_ptr<DmClient> client_;
    DmSettings settings_fallback_;
};

}  // namespace skynet::net
