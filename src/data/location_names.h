#pragma once

// Port of SkyNet.Game/Hud/LocationNames.cs: the "YOU ENTERED <location>"
// status line of a level start (SKYNET.EXE v1.01 FUN_00136768). The rows name
// Future Shock's maps and the generic city buildings; no SkyNET campaign map
// has one.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "data/table_rows.h"

namespace skynet::data {

class LocationNames {
public:
    static constexpr int row_size = 0x26;
    static constexpr int name_size = 36;
    static constexpr int max_rows = 512;

    LocationNames(std::string prefix,
                  std::vector<data::LocationRow> rows);

    /// No line for any map.
    static LocationNames empty();

    /// The shipped table (assets/tables location_names).
    static LocationNames load();

    /// The text before the name ("YOU ENTERED").
    const std::string& prefix() const { return prefix_; }

    /// The rows in table order (the first row of a map wins, as DOS's scan).
    const std::vector<data::LocationRow>& rows() const { return rows_; }

    /// The location name of MAP.<map>; nullopt when the table has none.
    std::optional<std::string> name_of(int map) const;

    /// The status line DOS queues on entering MAP.<map>; nullopt for none.
    std::optional<std::string> entered_line(int map) const;

private:
    std::string prefix_;
    std::vector<data::LocationRow> rows_;
};

}  // namespace skynet::data
