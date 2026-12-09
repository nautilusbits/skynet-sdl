#pragma once

// Port of the shared part of SkyNet.Game/Net/DmHeadless.cs: the options of a
// deathmatch run (the command line, the network screens, the dedicated
// server), and DmHost.cs's door rules they build. The headless run itself
// joins with the rest of the Net port.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/net/net_address.h"
#include "retroeng/net/transport.h"
#include "formats/net_level_list.h"
#include "net/dm_protocol.h"
#include "net/dm_state.h"

namespace skynet::net {

using retroeng::net::IpAddress;

/// A server's door rules (the dedicated server's config): a password and the
/// idle drop. The address rules (bans, connections per address) are checked
/// before a connection is accepted (RetroEng.Net.UdpTransport.Screen).
struct DmHostPolicy {
    /// DmProtocol::password_key of the password; null: no password.
    std::optional<std::array<std::uint8_t, 32>> password_key;

    /// A client that neither moves, turns, fires, speaks nor uses anything for
    /// this long is dropped (0: never).
    double idle_seconds = 0.0;
};

/// Options of a headless deathmatch run (DmHeadless).
struct DmRunOptions {
    /// Host this map (MAP.605, 605); null = join.
    std::optional<int> host_map;
    std::optional<std::string> join_host;
    int port = DmProtocol::default_port;
    std::string name = "PLAYER";
    DmClass cls = DmClass::Human;

    /// Which of DOS's 13 avatars to wear (--avatar=1..13, the host and join
    /// screens); 0 or one not of `cls`: the class's default.
    int avatar = 0;

    /// The host's CLASSES (--classes=dos|balanced, the menu's CLASSES,
    /// server.json's `classes`).
    DmClassRules classes = DmClassRules::Balanced;

    /// Bind the server to this address (the smoke test: 127.0.0.1).
    std::optional<IpAddress> bind;
    bool discovery = true;
    int bots = 0;

    /// Bot skill 0-2 (bot_brain.gd SKILL).
    int bot_skill = 1;
    int time_limit_minutes = 0;

    /// The round's goal (--goal, the menu's GOAL); null: NETLEVEL.PRS's.
    std::optional<DmGoal> goal;

    /// The goal's limit (--goal-limit / --frags, the menu's box after GOAL;
    /// 0 none); null: DOS's default for the goal (DmSettings::default_limit).
    std::optional<int> goal_limit;

    /// The console's cheats work in this game (--cheats, the menu's CHEATS).
    bool cheats = false;

    /// Seconds before the run gives up (0 = runs until stopped).
    double quit_after = 0.0;

    /// The two-process check: see each other, trade one hit, leave.
    bool smoke = false;

    /// The dedicated server's check (--smoke=dedicated, a client): the lower of
    /// two players shoots the other until the round ends, and both pass once
    /// the server has moved them to the next map.
    bool smoke_dedicated = false;
    std::optional<std::string> data;

    /// The host's MAX # PLAYERS (the network menu); null: NETLEVEL.PRS's.
    std::optional<int> max_players;

    /// The host's REPLENISH (the network menu); null: NETLEVEL.PRS's.
    std::optional<bool> replenish;

    /// The host's item counts by NETLEVEL key (the network menu); null:
    /// NETLEVEL.PRS's.
    std::optional<std::map<std::string, int>> items;

    /// The server's password (--password): a joiner proves it, a dedicated
    /// server from the menu asks for it.
    std::optional<std::string> password;

    /// No local player: the menu's DEDICATED (the server runs behind the
    /// status screen).
    bool dedicated = false;

    /// The master server ("host:port"): a public host announces itself there, a
    /// joiner asks it for an introduction (--master, the settings' net.master).
    std::optional<std::string> master;

    /// The host announces itself to `master` (--public, the menu's PUBLIC).
    bool public_game = false;

    /// Join through `master`'s NAT introduction (an INTERNET list entry; a
    /// direct connection when no introduction comes).
    bool introduce = false;

    /// A client finds the server of this name in `master`'s list and joins it
    /// through the introduction (--find: tools/net-smoke.ps1 -Master).
    std::optional<std::string> find;

    /// The server's settings for `level`: NETLEVEL.PRS's, with these options'
    /// limits, bots and overrides.
    DmSettings settings_for(const formats::NetLevel& level) const;

    /// A host's door rules: `password`'s key (the menu's PASSWORD, --password
    /// on --host); only the key is kept.
    DmHostPolicy host_policy() const;

    /// The transport's peer cap for `settings`.
    static int cap(const DmSettings& settings);
};

/// The client transport of a join (DmHeadless's ClientTransport): through the
/// master server's NAT introduction when `introduce` and both addresses parse,
/// else a direct UDP connection to `join_host`:`port`. Null when there is no
/// host to join or no socket can be opened.
std::unique_ptr<retroeng::net::NetTransport> client_transport(
    const DmRunOptions& o);

}  // namespace skynet::net
