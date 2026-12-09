#pragma once

// Port of SkyNet.Game/Net/BanList.cs: a dedicated server's bans by address,
// kept in a JSON file (`ban_file`) so they outlast the server:
//   { "bans": [ { "address": "203.0.113.7", "name": "...", "reason": "...",
//                 "when": "..." } ] }
// No file: the bans last until the server stops. The engine is IPv4-only, so
// an address is retroeng::net::IpAddress (the C# mapped-IPv4 normalisation is
// the identity).

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/net/net_address.h"

namespace skynet::net {

using retroeng::net::IpAddress;

/// One banned address: who it was, why, when (UTC, ISO 8601).
struct BanEntry {
    std::string address;
    std::string name;
    std::string reason;
    std::string when;
};

class BanList {
public:
    explicit BanList(std::string path = {})
        : path_(path.empty() ? std::nullopt : std::optional<std::string>(
                                                      std::move(path))) {}

    /// Reads the file (none yet: an empty list); a broken file throws
    /// retroeng::JsonDataException.
    static BanList load(std::string_view path);

    /// The file the list is kept in; nullopt when it lasts only as long as the
    /// server.
    const std::optional<std::string>& path() const { return path_; }
    const std::vector<BanEntry>& entries() const { return bans_; }

    bool is_banned(const IpAddress& address) const;
    std::optional<BanEntry> find(const IpAddress& address) const;

    /// Bans `address` (once) and saves; the entry.
    BanEntry add(const IpAddress& address, std::string name, std::string reason);

    /// Lifts the ban on `address`; false when there was none.
    bool remove(const IpAddress& address);

    void save() const;

private:
    std::optional<std::string> path_;
    std::vector<BanEntry> bans_;
};

}  // namespace skynet::net
