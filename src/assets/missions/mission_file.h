#pragma once

// Port of SkyNet.Game/Campaign/MissionFile.cs: a SkyNET or Future Shock mission
// as a world file (docs/formats/mission.md): the map instances (block = the
// baked MAP.NNN, layer = the MAP file's records; a group names the place
// variant maps share), the 0xF0 exits as links (source = the exit record's file
// offset, arrival = the marker set), the start, and the game section: the
// mission number, the briefing the objective counter comes from, the table's
// vehicle mode, the next mission and the torpedo ride. Each instance carries
// its music and vehicle as properties.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/world_definition.h"
#include "formats/game_data.h"
#include "assets/missions/mission_table.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::missions {

/// Mission 5's scripted torpedo flight as a mission file names it: on instance
/// `at` entered from `after`, the ride runs and ends on `to` at marker set
/// `arrival` (TorpedoRide).
struct MissionTorpedo {
    std::string at;
    std::string after;
    std::string to;
    int arrival = 0;

    bool operator==(const MissionTorpedo& other) const {
        return at == other.at && after == other.after && to == other.to &&
               arrival == other.arrival;
    }
    bool operator!=(const MissionTorpedo& other) const {
        return !(*this == other);
    }
};

class MissionFile {
public:
    /// The game section's own version (inside a WorldDefinition::Version
    /// file).
    static constexpr int game_version = 1;
    static constexpr const char* music_property = "music";
    static constexpr const char* vehicle_property = "vehicle";

    const retroeng::WorldDefinition& world() const noexcept { return world_; }
    formats::GameKind game() const noexcept { return game_; }
    int number() const noexcept { return number_; }
    /// The briefing in MDMDBRIF.BSA ("210.TXT"); its [M1]..[M5] entries are
    /// the counter. Null: none.
    const std::optional<std::string>& briefing() const noexcept {
        return briefing_;
    }
    /// The mission table's mode (+0x08).
    PlayerMode mode() const noexcept { return mode_; }
    /// The mission after this one; null at the campaign's end.
    std::optional<int> next() const noexcept { return next_; }
    const std::optional<MissionTorpedo>& torpedo() const noexcept {
        return torpedo_;
    }

    /// The file's path in the system mod and in a mod.
    static std::string path_of(int mission);
    /// "MAP.210" for map 210: how blocks and layers are named.
    static std::string map_name(int map);
    /// The instance id the generator gives MAP.<map>'s first instance (and an
    /// old save's map).
    static std::string default_id(int map);
    /// MAP.NNN's number; -1 when `name` is not one.
    static int map_of(std::string_view name);

    /// The map whose records drive `instance`: its layer's base map (an
    /// instance's layer is "MAP.NNN", or a named layer in the mods); -1 when
    /// unknown.
    static int layer_map(const retroeng::WorldInstance& instance,
                         const retroeng::VirtualFileSystem* vfs = nullptr);
    /// The map whose block `instance` draws.
    static int block_map(const retroeng::WorldInstance& instance);

    /// The first instance whose layer is MAP.<map>; null when none.
    const retroeng::WorldInstance* instance_of(
        int map, const retroeng::VirtualFileSystem* vfs = nullptr) const;

    static const std::string* music(const retroeng::WorldInstance& instance);
    static std::optional<PlayerMode> vehicle(
        const retroeng::WorldInstance& instance);

    static std::string mode_name(PlayerMode mode);
    static std::string game_name(formats::GameKind game);

    /// Builds the file's world from its parts (the generator, tests).
    static MissionFile create(
        formats::GameKind game, int number, std::optional<std::string> briefing,
        PlayerMode mode, std::optional<int> next,
        std::optional<MissionTorpedo> torpedo,
        const retroeng::WorldStart& start,
        std::vector<retroeng::WorldInstance> instances,
        std::vector<retroeng::WorldLink> links, std::string source_hash = "",
        std::vector<retroeng::WorldInput> inputs = {},
        const retroeng::VirtualFileSystem* vfs = nullptr);

    /// Reads and validates a mission file; WorldFormatException when it is not
    /// a valid one.
    static MissionFile parse(std::string_view utf8,
                             const retroeng::VirtualFileSystem* vfs = nullptr);

    /// The SkyNET reading of `world`, validated.
    static MissionFile from(const retroeng::WorldDefinition& world,
                            const retroeng::VirtualFileSystem* vfs = nullptr);

    std::string to_json() const;

private:
    MissionFile(retroeng::WorldDefinition world, formats::GameKind game,
                int number, std::optional<std::string> briefing,
                PlayerMode mode, std::optional<int> next,
                std::optional<MissionTorpedo> torpedo)
        : world_(std::move(world)),
          game_(game),
          number_(number),
          briefing_(std::move(briefing)),
          mode_(mode),
          next_(next),
          torpedo_(std::move(torpedo)) {}

    static std::string str(const retroeng::JsonItem& o,
                           const char* key);
    static int integer(const retroeng::JsonItem& o, const char* key);
    /// "$.game.key (line L, column C): " for a member of a parsed file,
    /// "game.key: " for one built in code.
    static std::string where(const retroeng::JsonItem& o, const char* key);
    static PlayerMode parse_mode(std::string_view text);

    retroeng::WorldDefinition world_;
    formats::GameKind game_ = formats::GameKind::None;
    int number_ = 0;
    std::optional<std::string> briefing_;
    PlayerMode mode_ = PlayerMode::Foot;
    std::optional<int> next_;
    std::optional<MissionTorpedo> torpedo_;
};

}  // namespace skynet::missions
