#pragma once

// Port of SkyNet.Game/Net/ServerConfig.cs: a dedicated server's configuration
// (`SkyNet --dedicated --config server.json`, docs/multiplayer.md "Dedicated
// server"), read with the engine's JsonItem (comments and trailing commas
// allowed). Every key is optional; an unknown key or a wrong value fails with
// the file, the JSON path, the line and the column. The menu's DEDICATED
// builds one from the host screen (from_options).

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/net/net_address.h"
#include "formats/bytes.h"
#include "formats/net_level_list.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_state.h"

namespace skynet::net {

using retroeng::net::IpAddress;

/// One arena of a dedicated server's rotation, with what it changes of the
/// server's defaults (nullopt: the default, which is itself NETLEVEL.PRS's
/// when the server sets nothing).
struct RotationEntry {
    int map = 605;
    std::optional<DmGoal> goal;
    std::optional<int> goal_limit;
    std::optional<int> time_limit_minutes;
    std::optional<int> bots;
    std::optional<int> bot_skill;
    std::optional<int> max_players;
    std::optional<bool> replenish;
    std::optional<std::map<std::string, int>> items;
};

/// A config file that is not there (the C# FileNotFoundException case).
class ServerConfigIoError : public std::runtime_error {
public:
    explicit ServerConfigIoError(const std::string& message)
        : std::runtime_error(message) {}
};

struct ServerConfig {
    std::string name = "SKYNET DEDICATED";
    int port = DmProtocol::default_port;
    /// The address to serve on; nullopt: every interface.
    std::optional<IpAddress> bind;
    /// Human players at most (bots do not count), 1-16.
    int max_players = 8;
    /// Connections from one address at most (0: no limit).
    int max_per_address = 2;
    /// DmProtocol::password_key of the password (from `password` or
    /// `password_sha256`); nullopt: none.
    std::optional<std::array<std::uint8_t, 32>> password_key;
    bool cheats = false;
    /// CLASSES: DOS (equal classes) or BALANCED (the machine at 0.9 of the
    /// pace; the default).
    DmClassRules classes = DmClassRules::Balanced;
    /// Announce to the master server (master; docs/multiplayer.md "Master
    /// server").
    bool public_game = false;
    /// The master server's address (host:port), for public_game.
    std::string master;
    /// Answer LAN browsers on DmProtocol::discovery_port.
    bool discovery = true;
    /// Sent to every joiner as a chat line from the server ("" none).
    std::string motd;
    /// The log file ("" none); a relative path is beside the config file.
    std::string log_file = "logs/server.log";
    /// The ban list ("" none: bans last until the server stops); relative to
    /// the config.
    std::string ban_file = "bans.json";
    /// Record every round as a network demo (docs/demos.md "Network demos")
    /// into demo_folder.
    bool record_demos = false;
    /// Where the round demos go; a relative path is beside the config file.
    std::string demo_folder = "demos";
    /// Seconds without movement or action before a client is dropped (0:
    /// never).
    double idle_kick_seconds = 300.0;
    /// Seconds without a packet before a connection is given up.
    double timeout_seconds = 10.0;
    /// Seconds the round's end stays up before the next map.
    double intermission_seconds = 10.0;
    int bots = 0;
    int bot_skill = 1;
    /// Defaults for every rotation entry.
    std::optional<DmGoal> goal;
    std::optional<int> goal_limit;
    int time_limit_minutes = 10;
    std::vector<RotationEntry> rotation{RotationEntry{}};
    /// The folder relative paths are taken from (the config file's).
    std::string base_folder;

    static const std::array<const char*, 26>& keys();
    static const std::array<const char*, 9>& entry_keys();

    /// Reads `path`; JsonDataException (or ServerConfigIoError) when it cannot.
    /// describe() words either for a person.
    static ServerConfig load(const std::string& path);

    /// A load failure as one line: the file, then where in it and what is
    /// wrong.
    static std::string describe(const std::string& path,
                                const std::exception& e);

    static ServerConfig parse(formats::ByteSpan json);

    /// A path of this config (the log, the bans) made absolute from its
    /// folder.
    std::string resolve(std::string_view path) const;

    /// The run options (and settings) of rotation entry `index`.
    DmRunOptions options_for(int index) const;

    /// The server's settings for rotation entry `index` on `level`.
    DmSettings settings_for(int index,
                            const formats::NetLevel& level) const;

    /// The host screen's choices as a one-map server (the menu's DEDICATED).
    static ServerConfig from_options(const DmRunOptions& options,
                                     std::string base_folder);

private:
    static RotationEntry entry_of(const retroeng::JsonItem& e);
    static std::map<std::string, int> items_of(const retroeng::JsonItem& it);
    static int map_of(const retroeng::JsonItem& e);
    static DmGoal goal_of(const retroeng::JsonItem& e);
    static DmClassRules rules_of(const retroeng::JsonItem& e);
    static double seconds(const retroeng::JsonItem& e, double min,
                          double max);
    static std::string text_of(const retroeng::JsonItem& e, int max);
    static void unknown(const retroeng::JsonItem& object,
                        const std::array<const char*, 26>& known);
    static void unknown(const retroeng::JsonItem& object,
                        const std::array<const char*, 9>& known);
};

}  // namespace skynet::net
