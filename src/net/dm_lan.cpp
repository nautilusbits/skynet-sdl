// Port of SkyNet.Game/Net/DmLan.cs.

#include "net/dm_lan.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/net/transport.h"
#include "retroeng/net/udp_socket.h"

namespace skynet::net {

std::unique_ptr<retroeng::net::DiscoveryBrowser> DmLan::start_browser() {
    std::vector<IpAddress> targets = retroeng::net::broadcast_addresses();
    targets.push_back(IpAddress::loopback());
    return start_browser(DmProtocol::discovery_port, targets);
}

std::unique_ptr<retroeng::net::DiscoveryBrowser> DmLan::start_browser(
    int discovery_port, const std::vector<IpAddress>& targets,
    const IpAddress* bind) {
    const std::string_view magic(DmProtocol::discovery_magic);
    const retroeng::net::ByteSpan span{
        reinterpret_cast<const std::uint8_t*>(magic.data()), magic.size()};
    return retroeng::net::DiscoveryBrowser::start(span, discovery_port, bind,
                                                  &targets);
}

std::vector<LanGame> DmLan::games(
    const retroeng::net::DiscoveryBrowser& browser) {
    // The browser's replies, this machine's own first so its LAN address wins
    // the dedup below over the loopback copy of the same server.
    std::vector<std::pair<retroeng::net::IpEndpoint,
                          const retroeng::net::DiscoveredServer*>>
        found;
    found.reserve(browser.servers().size());
    for (const auto& [endpoint, server] : browser.servers()) {
        found.emplace_back(endpoint, &server);
    }
    std::sort(found.begin(), found.end(),
              [](const auto& a, const auto& b) {
                  const int la = a.first.address.is_loopback() ? 1 : 0;
                  const int lb = b.first.address.is_loopback() ? 1 : 0;
                  if (la != lb) {
                      return la < lb;
                  }
                  return a.first.text() < b.first.text();
              });

    std::vector<LanGame> list;
    for (const auto& entry : found) {
        const auto info = DmProtocol::read_discovery_info(
            retroeng::net::ByteSpan{entry.second->info.data(),
                                    entry.second->info.size()});
        if (!info || info->port < 1 || info->port > 65535) {
            continue;
        }

        LanGame game;
        game.address = entry.second->from.address;
        game.port = info->port;
        game.name = info->name;
        game.map = info->map;
        game.players = info->players;
        game.bots = info->bots;
        game.max = info->max;
        game.password = info->password;

        const bool listed =
            game.address.is_loopback() &&
            std::any_of(list.begin(), list.end(), [&game](const LanGame& g) {
                return g.name == game.name && g.map == game.map &&
                       g.port == game.port;
            });
        if (!listed) {
            list.push_back(std::move(game));
        }
    }

    std::sort(list.begin(), list.end(), [](const LanGame& a, const LanGame& b) {
        if (a.name != b.name) {
            return a.name < b.name;
        }
        return a.endpoint() < b.endpoint();
    });
    return list;
}

}  // namespace skynet::net
