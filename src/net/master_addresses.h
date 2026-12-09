#pragma once

// Port of SkyNet.Game/Net/MasterAddresses.cs: where the master server's address
// comes from (docs/multiplayer.md "Master server"). The repo holds no real
// address: the default is empty. In order:
// the command line (--master) or server.json's master, the settings file's
// net.master, then masters.txt beside the game (one host[:port] per line;
// empty lines and comments after '#' or "//" are skipped; the first usable line
// is the one used).

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace skynet::net {

class MasterAddresses {
public:
    static constexpr const char* file_name = "masters.txt";

    /// Whether `address` can be used (host[:port], the port 1-65535).
    static bool usable(std::string_view address);

    /// The usable lines of `folder`/masters.txt (none when it is missing or
    /// unreadable).
    static std::vector<std::string> from_file(const std::string& folder);

    static std::vector<std::string> parse(std::string_view text);

    /// The first usable of `explicitly` (command line / server.json),
    /// `settings` (net.master), then masters.txt in `folder`; nullopt: none
    /// set.
    static std::optional<std::string> pick(std::string_view explicitly,
                                           std::string_view settings,
                                           const std::string& folder);
};

}  // namespace skynet::net
