#include "audio/wav_writer.h"

#include <cstddef>

#include "retroeng/audio/wav_writer.h"

#include "audio/midi_synth.h"

namespace skynet::audio {

std::vector<std::uint8_t> WavWriter::render_song(const formats::HmiFile& song,
                                                 double seconds,
                                                 int sample_rate) {
    MidiSynth synth(sample_rate);
    synth.play(song);
    const int frames = static_cast<int>(seconds * sample_rate);
    std::vector<float> buffer(
        static_cast<std::size_t>(frames > 0 ? frames : 0) * 2);
    synth.render(buffer.data(), buffer.size());
    return retroeng::audio::WavWriter::encode(buffer, sample_rate);
}

}  // namespace skynet::audio
