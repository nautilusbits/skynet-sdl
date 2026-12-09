#include "gameplay/campaign/mission_library.h"

#include <cstdint>
#include <vector>

#include "assets/missions/mission_file.h"
#include "assets/missions/mod_missions.h"
#include "formats/briefing.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "world/missions/mission_generator.h"

namespace skynet::campaign {

std::shared_ptr<missions::MissionFile> MissionLibrary::file(
    const missions::Mission& mission) {
    std::shared_ptr<missions::MissionFile> provided;
    if (provider_) {
        provided = provider_(mission);
    }
    // The provider's, else a mod's added mission.
    if (!provided) {
        provided = missions::ModMissions::file(data_.game(), mission.number);
    }
    if (provided) {
        const retroeng::WorldDefinition& world = provided->world();
        const retroeng::WorldInstance* start =
            world.instance(world.start().instance);
        if (start != nullptr &&
            data_.load_map(missions::MissionFile::layer_map(*start))) {
            return provided;
        }
    }

    const auto found = generated_.find(mission.number);
    if (found != generated_.end()) {
        return found->second;
    }
    auto made = std::make_shared<missions::MissionFile>(
        missions::MissionGenerator::build(data_, mission));
    generated_.emplace(mission.number, made);
    return made;
}

std::shared_ptr<const formats::Briefing> MissionLibrary::briefing(
    const std::optional<std::string>& name) const {
    if (!name) {
        return nullptr;
    }

    std::optional<std::vector<std::uint8_t>> bytes;
    if (data_.exists("MDMDBRIF.BSA")) {
        const std::unique_ptr<formats::BsaArchive> brif =
            data_.open_archive("MDMDBRIF.BSA");
        if (brif) {
            bytes = brif->read(*name);
        }
    }
    if (!bytes) {
        bytes = missions::ModMissions::briefing(*name);
    }
    if (!bytes) {
        return nullptr;
    }
    return std::make_shared<const formats::Briefing>(
        formats::Briefing::parse(formats::ByteSpan(*bytes)));
}

}  // namespace skynet::campaign
