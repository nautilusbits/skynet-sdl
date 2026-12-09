#pragma once

// Port of SkyNet.Edit/EditorAudio.cs: the editor's sound output: the engine's
// device and mixer, one sample voice at a time, and the game's MusicPlayer
// (HMI through its MIDI synth). Made on first use; offscreen the device is
// muted (mixed and dropped, so voices still end on time).

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/audio/audio_device.h"
#include "retroeng/audio/voice_stealing.h"
#include "formats/hmi_file.h"
#include "audio/music_player.h"

namespace retroeng::audio {
class Sound;
}

namespace skynet::editor {

class EditorAudio {
public:
    using ReadSong = audio::MusicPlayer::ReadSongFn;

    EditorAudio(retroeng::audio::Output output, ReadSong read_song);
    ~EditorAudio();

    EditorAudio(const EditorAudio&) = delete;
    EditorAudio& operator=(const EditorAudio&) = delete;

    /// Whether a device plays (false: muted).
    bool audible();

    /// Once a frame: the clock, and a muted device mixes the time that passed.
    void tick(double now, float delta);

    /// Plays `sound` alone (the last one stops).
    void play(std::shared_ptr<const retroeng::audio::Sound> sound);

    void stop();

    /// The sample playing and how far in (0-1); none when nothing does.
    struct Playing {
        std::shared_ptr<const retroeng::audio::Sound> sound;
        float done = 0.0f;
    };
    std::optional<Playing> sample();

    /// A song by file name, parsed; null when it is missing or does not parse.
    const formats::HmiFile* song(std::string_view name);

    /// Plays `song` looping (the one playing stops).
    void play_song(std::string_view song);

    void stop_song();

    /// The song playing and the seconds since it started (looped onto its
    /// length); none when none.
    struct SongAt {
        std::string name;
        double seconds = 0.0;
    };
    std::optional<SongAt> song_at();

    /// Ends the preview: the maps load as the editor reads them again.
    void dispose();

private:
    retroeng::audio::AudioDevice& device();
    audio::MusicPlayer& music();

    retroeng::audio::Output output_;
    ReadSong read_song_;
    std::unique_ptr<retroeng::audio::AudioDevice> device_;
    std::unique_ptr<audio::MusicPlayer> music_;
    retroeng::audio::VoiceHandle voice_ =
        retroeng::audio::VoiceHandle::none();
    std::shared_ptr<const retroeng::audio::Sound> playing_;
    double started_ = 0.0;
    double song_started_ = 0.0;
    double now_ = 0.0;
};

}  // namespace skynet::editor
