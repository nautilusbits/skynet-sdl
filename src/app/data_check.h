#pragma once

// Port of SkyNet.App/AppHost.DataVersion.cs: the data folders against the
// known releases (issue #20), and the data's fingerprint, which keys the
// bakes.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "formats/game_data.h"
#include "storage/data_versions.h"

namespace skynet::app {

/// A data folder and its game.
using DataFolder = std::pair<std::string, formats::GameKind>;

/// The folders whose data is an unknown release, each logged file by file (for
/// players to send in); the title shows UNKNOWN GAME DATA (menu::DataNotice).
std::vector<storage::DataCheck> unknown_data(
    const std::vector<DataFolder>& folders);

/// The data's fingerprint, worked out once per data folder.
class DataPrint {
public:
    /// Null when it cannot be worked out.
    const std::string* of(const formats::GameData& data);

private:
    /// The data folder and its fingerprint.
    std::optional<std::pair<std::string, std::string>> print_;
};

}  // namespace skynet::app
