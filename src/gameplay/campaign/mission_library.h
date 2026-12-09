#pragma once

// The mission files and briefings a session plays from.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "assets/missions/mission_table.h"

namespace skynet::formats {
class Briefing;
class GameData;
}  // namespace skynet::formats

namespace skynet::missions {
class MissionFile;
}

namespace skynet::campaign {

class MissionLibrary {
public:
    using Provider = std::function<std::shared_ptr<missions::MissionFile>(
        const missions::Mission&)>;

    /// `data` and `provider` (null: none) must outlive the library.
    MissionLibrary(const formats::GameData& data, const Provider& provider)
        : data_(data), provider_(provider) {}

    /// The mission's file: the provider's (a mod's or the system mod's), else
    /// generated from the data (kept for the session). One whose start map is
    /// not in the data is not used.
    std::shared_ptr<missions::MissionFile> file(
        const missions::Mission& mission);
    /// The data's or a mod's; null: none.
    std::shared_ptr<const formats::Briefing> briefing(
        const std::optional<std::string>& name) const;

private:
    const formats::GameData& data_;
    const Provider& provider_;
    std::map<int, std::shared_ptr<missions::MissionFile>> generated_;
};

}  // namespace skynet::campaign
