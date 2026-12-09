#include "audio/music_tracks.h"

#include "formats/map_file.h"

namespace skynet::audio {

using skynet::formats::MapEntityVariant;

int MusicTracks::map_type_of(const formats::MapFile& map) {
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() == MapEntityVariant::Sprite && entity.is_marker() &&
            entity.marker_type == map_type_marker) {
            return entity.param16;
        }
    }

    return 0;
}

}  // namespace skynet::audio
