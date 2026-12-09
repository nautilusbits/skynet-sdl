#pragma once

// Port of SkyNet.Game/Audio/MovieCues.cs: Future Shock's BEGIN and END, VIDs
// without sound blocks. DOS (FUN_00143fba, from 0x11d4a9) plays .RAW
// one-shots from MDMDSFXS.BSA as the frames come, by the {name, cue list}
// table at 0x3559e:
//
//   list  u32 -> the names (NUL-separated, -1 ends), then 16-byte cues:
//         i32 frame, i32 name index, i32 volume (0-127), callback 0x1440ec
//         (play once); frame -1 ends
//
// A cue fires once its frame count has been decoded (frame 1: with the first
// picture). The port mixes the cues into one track the movie's length, so
// the picture clock follows it as a VID's own sound.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "retroeng/audio/sound.h"

namespace skynet::formats {
class VidFile;
}

namespace skynet::audio {

class MovieCues {
public:
    /// A clip by file name; null: skipped.
    using Clip = std::function<std::shared_ptr<const retroeng::audio::Sound>(
        const std::string& name)>;

    /// The cues of `movie` (BEGIN, END; any case) mixed into one mono track
    /// at SoundBank::raw_rate, the movie's length; clips past its end are
    /// cut, as DOS fades them when the pictures stop. Nullopt for a movie
    /// without cues.
    static std::optional<retroeng::audio::Sound> soundtrack(
        std::string_view movie, const formats::VidFile& vid,
        const Clip& sound);
};

}  // namespace skynet::audio
