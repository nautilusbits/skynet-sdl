#pragma once

// Port of SkyNet.Game/Audio/WavWriter.cs: a song rendered as 16-bit stereo PCM
// WAV (listen checks, debugging).

#include <cstdint>
#include <vector>

namespace skynet::formats {
class HmiFile;
}

namespace skynet::audio {

class WavWriter {
public:
    /// The first `seconds` of a song straight from the synth (no mixer, no bus
    /// volume or filter), as a WAV file.
    static std::vector<std::uint8_t> render_song(const formats::HmiFile& song,
                                                 double seconds,
                                                 int sample_rate = 44100);
};

}  // namespace skynet::audio
