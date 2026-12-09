#pragma once

// Port of tools/SkyNet.Master/MasterSettings.cs: master.json (docs/
// multiplayer.md "Master server"), read with the engine's JsonItem. Every key
// is optional, comments and trailing commas are allowed; an unknown key or a
// wrong value throws JsonDataException with the JSON path, line and column.

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/net/master/master_server.h"

namespace skynet::master {

/// A config file that cannot be read (C#'s IOException case).
class MasterFileError : public std::runtime_error {
public:
    explicit MasterFileError(const std::string& message)
        : std::runtime_error(message) {}
};

/// The master's settings and its log file ("" none; absolute after load()).
struct MasterFile {
    retroeng::net::master::MasterConfig config;
    std::string log_file;
};

class MasterSettings {
public:
    static constexpr std::size_t key_count = 15;

    /// Every key master.json may hold.
    static const std::array<const char*, key_count>& keys();

    /// Reads `path`; a relative log_file becomes absolute from the file's
    /// folder. Throws JsonDataException or MasterFileError.
    static MasterFile load(const std::string& path);

    /// Reads master.json's text; throws JsonDataException.
    static MasterFile parse(std::string_view json);

private:
    static std::optional<retroeng::net::IpAddress> bind_of(
        const retroeng::JsonItem& item);
    static std::vector<std::string> games_of(const retroeng::JsonItem& item);
    /// A number in min..max, or nullopt when the key is absent.
    static std::optional<double> number(const retroeng::JsonItem& root,
                                        std::string_view key, double min,
                                        double max);
};

}  // namespace skynet::master
