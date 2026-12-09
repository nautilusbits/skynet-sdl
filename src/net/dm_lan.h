#pragma once

// Port of SkyNet.Game/Net/DmLan.cs: the join screen's side of LAN discovery
// (the engine's DiscoveryBrowser, the Godot port's net_discovery.gd).

#include <memory>
#include <string>
#include <vector>

#include "retroeng/net/lan_discovery.h"
#include "retroeng/net/net_address.h"
#include "net/dm_protocol.h"

namespace skynet::net {

using retroeng::net::IpAddress;

/// A game on the LAN as the join screen lists it: where to connect and what
/// its discovery reply says.
struct LanGame {
    IpAddress address;
    int port = 0;
    std::string name;
    std::string map;
    int players = 0;
    int bots = 0;
    int max = 0;
    bool password = false;

    /// The address field's text for it (ip:port).
    std::string endpoint() const {
        return address.text() + ":" + std::to_string(port);
    }
};

class DmLan {
public:
    /// A browser on the deathmatch's discovery port: every broadcast address
    /// (the Godot port's targets) and this machine's loopback, so a game hosted
    /// on the same computer shows too. Null without a socket.
    static std::unique_ptr<retroeng::net::DiscoveryBrowser> start_browser();

    static std::unique_ptr<retroeng::net::DiscoveryBrowser> start_browser(
        int discovery_port, const std::vector<IpAddress>& targets,
        const IpAddress* bind = nullptr);

    /// The browser's servers read back, sorted by name then address; a game on
    /// this machine answering on its LAN address and the loopback is listed
    /// once, by the LAN address.
    static std::vector<LanGame> games(
        const retroeng::net::DiscoveryBrowser& browser);
};

}  // namespace skynet::net
