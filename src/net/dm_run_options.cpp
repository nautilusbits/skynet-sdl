// Port of the shared part of SkyNet.Game/Net/DmHeadless.cs and DmHost.cs's
// DmHostPolicy.

#include "net/dm_run_options.h"

#include <algorithm>
#include <memory>
#include <string>

#include "retroeng/core/log.h"
#include "retroeng/net/master/master_protocol.h"
#include "retroeng/net/udp_transport.h"

namespace skynet::net {

namespace {

using retroeng::net::IpAddress;
using retroeng::net::IpEndpoint;
using retroeng::net::UdpTransport;

}  // namespace

DmSettings DmRunOptions::settings_for(const formats::NetLevel& level) const {
    const DmGoal chosen = goal.value_or(DmSettings::parse_goal(level.goal));
    const std::string own_name =
        DmProtocol::clean_text(name, DmProtocol::max_name_length) + "'s game";

    DmSettings settings = DmSettings::from(level, own_name);
    settings.time_limit_minutes = time_limit_minutes;
    settings.goal = chosen;
    settings.goal_limit = goal_limit.value_or(DmSettings::default_limit(chosen));
    settings.cheats = cheats;
    settings.bots = bots;
    settings.bot_skill = bot_skill;
    settings.max_players = max_players.value_or(level.max_players);
    settings.replenish = replenish.value_or(level.replenish);
    settings.items = items.value_or(level.items);
    settings.classes = classes;
    return settings;
}

DmHostPolicy DmRunOptions::host_policy() const {
    DmHostPolicy policy;
    if (password && !password->empty()) {
        policy.password_key = DmProtocol::password_key(*password);
    }
    return policy;
}

int DmRunOptions::cap(const DmSettings& settings) {
    return settings.max_players > 0
               ? std::min(settings.max_players, DmProtocol::max_peers)
               : DmProtocol::max_peers;
}

std::unique_ptr<retroeng::net::NetTransport> client_transport(
    const DmRunOptions& o) {
    IpAddress ip;
    std::string master_host;
    int master_port = 0;
    if (o.introduce && o.join_host && IpAddress::try_parse(*o.join_host, ip) &&
        o.master &&
        retroeng::net::master::protocol::try_parse_address(
            *o.master, retroeng::net::master::protocol::default_port,
            master_host, master_port)) {
        std::unique_ptr<UdpTransport> t = UdpTransport::connect_introduced(
            IpEndpoint{ip, static_cast<std::uint16_t>(o.port)}, master_host,
            master_port, DmProtocol::app_key);
        if (t) {
            auto told = std::make_shared<bool>(false);
            t->nat_introduced = [told](const IpEndpoint& from) {
                if (!*told) {
                    *told = true;
                    retroeng::Log::info(
                        "Net",
                        "the master server introduced this client: the "
                        "server's punch came from " +
                            from.text());
                }
            };
        }
        return t;
    }

    if (!o.join_host) {
        return nullptr;
    }

    return UdpTransport::connect(*o.join_host, o.port, DmProtocol::app_key);
}

}  // namespace skynet::net
