#pragma once

// skynet-master's command line (tools/SkyNet.Master/Program.cs):
//   skynet-master [--config master.json] [--port N] [--bind IP] [--quit-after S]
// Each option takes "--key value" or "--key=value".

#include <optional>
#include <string>
#include <vector>

#include "retroeng/net/net_address.h"

namespace skynet::master {

/// What the command line asks for.
enum class OptionsVerdict {
    /// Serve.
    Run,
    /// Print the usage and stop (exit 0).
    Help,
    /// A bad option (exit 2); the error says which.
    Bad,
};

struct MasterOptions {
    static constexpr const char* usage =
        "skynet-master [--config master.json] [--port N] [--bind IP] "
        "[--quit-after S]";

    std::optional<std::string> config;
    /// Overrides master.json's port.
    std::optional<int> port;
    /// Overrides master.json's bind.
    std::optional<retroeng::net::IpAddress> bind;
    /// Seconds before it stops by itself (0: never; the checks use it).
    double quit_after = 0.0;

    /// Reads `args` (without the program's name) into `out`.
    static OptionsVerdict parse(const std::vector<std::string>& args,
                                MasterOptions& out, std::string& error);
};

}  // namespace skynet::master
