#pragma once

// Port of SkyNet.Game/Audio/MusicTracks.cs: which song plays where. A map's
// maptype (marker type 6, its sub+2 value; 0 without one) indexes the
// twelve-entry track table of SKYNET.EXE (VA 0x4f9f9 in v1.00, 0x24-byte
// entries naming gamedata\TNNN.hmi). The 300-series songs are the multiplayer
// arenas; menus play TITLE.HMI.

#include <array>
#include <string_view>

namespace skynet::formats {
class MapFile;
}

namespace skynet::audio {

class MusicTracks {
public:
    static constexpr std::string_view title = "TITLE.HMI";
    /// The marker type that carries a map's maptype.
    static constexpr int map_type_marker = 6;

    static const std::array<std::string_view, 12>& by_map_type() {
        static const std::array<std::string_view, 12> tracks{
            "T200.HMI", "T205.HMI", "T204.HMI", "T206.HMI", "T201.HMI",
            "T202.HMI", "T205.HMI", "T300NEW.HMI", "T301.HMI", "T303.HMI",
            "T302.HMI", "T305.HMI",
        };
        return tracks;
    }

    /// The map's maptype: the first type-6 marker's value, 0 when there is
    /// none.
    static int map_type_of(const formats::MapFile& map);

    /// The song of a maptype; out of range plays maptype 0's.
    static std::string_view for_map_type(int map_type) {
        return by_map_type()[map_type >= 0 &&
                                     map_type <
                                         static_cast<int>(by_map_type().size())
                                 ? static_cast<std::size_t>(map_type)
                                 : 0];
    }

    static std::string_view for_map(const formats::MapFile& map) {
        return for_map_type(map_type_of(map));
    }
};

}  // namespace skynet::audio
