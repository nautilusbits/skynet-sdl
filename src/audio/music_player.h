#pragma once

// Port of SkyNet.Game/Audio/MusicPlayer.cs: the score — HMI songs rendered by
// MidiSynth (or SoundFontSynth, use_sound_font) on a producer thread into a
// StreamRing that one streamed voice plays on the music bus.
//
//   play(name) -> producer thread: parse, build instruments, fill the ring
//                    -> play_stream (music bus), then keeps the ring at least
//                       target_seconds full, rendering in small chunks
//
// A new song gets a new ring and voice, filled before it starts, so a change
// never plays the old song's tail or a gap. Songs loop unless played with
// loop: false.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <thread>
#include <unordered_map>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "retroeng/audio/stream_ring.h"
#include "formats/hmi_file.h"
#include "audio/midi_synth.h"
#include "audio/sound_fonts.h"
#include "audio/soundfont_synth.h"

namespace skynet::formats {
class GameData;
class MapFile;
}

namespace skynet::audio {

/// Why a .sf2 is asked for: the user picked it, or settings were applied
/// (which ask for the current one again).
enum class FontAsk { Pick, Setting };

class MusicPlayer {
public:
    /// The ring's size: half a second.
    static constexpr float ring_seconds = 0.5f;
    /// How full the producer keeps the ring.
    static constexpr float target_seconds = 0.3f;
    static constexpr int chunk_frames = 1024;
    /// The Godot port's default music volume.
    static constexpr float default_volume = 0.6f;

    /// A song's bytes by file name, nullopt when absent.
    using ReadSongFn = std::function<std::optional<std::vector<std::uint8_t>>(
        std::string_view)>;
    /// A .sf2's bytes, nullopt when it is not there (it may throw).
    using ReadFontFn =
        std::function<std::optional<std::vector<std::uint8_t>>()>;

    MusicPlayer(retroeng::audio::Mixer& mixer, ReadSongFn read_song);
    /// Music from the game's data folder (the loose T*.HMI and TITLE.HMI); the
    /// data must outlive the player.
    MusicPlayer(retroeng::audio::Mixer& mixer, const formats::GameData& data);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    /// The song playing (or about to), nullopt when none.
    std::optional<std::string> current() const;
    /// The music bus volume (0-1).
    float volume() const { return volume_.load(); }
    void set_volume(float value);
    /// Times the producer found the ring empty while a song played (it should
    /// stay 0).
    std::int64_t underruns() const { return underruns_.load(); }

    /// Plays a song by file name; a no-op when it already plays.
    void play(std::string_view name, bool loop = true);
    /// The song of a maptype (MusicTracks).
    void play_for_map_type(int map_type);
    /// The song of a map: its maptype marker picks it. A map with the same
    /// song as the last one keeps it playing.
    void play_for_map(const formats::MapFile& map);
    /// The menus' song.
    void play_title();
    void stop();

    /// MUSIC = SOUNDFONT: songs play through the .sf2 `id` that `read`
    /// returns (loaded on the producer thread, the playing song started again
    /// with it); nullopt `id`: the port's synth. A .sf2 that does not read
    /// leaves the port's synth. A .sf2 that failed while it played is not
    /// read again on a FontAsk::Setting while its `stamp` stays the same; a
    /// FontAsk::Pick reads it again.
    void use_sound_font(const std::optional<std::string>& id, ReadFontFn read,
                        FontStamp stamp = {}, FontAsk ask = FontAsk::Pick);

    /// A parsed song, cached; null when it is missing or does not parse.
    const formats::HmiFile* song(std::string_view name);

private:
    struct Request {
        std::string name;
        bool loop = true;
    };
    struct FontRequest {
        std::optional<std::string> id;
        ReadFontFn read;
        FontStamp stamp;
    };

    /// A .sf2 that failed while it played, as its file was then.
    struct FailedFont {
        std::string id;
        FontStamp stamp;
    };

    void run();
    /// One pass of the producer: requests, then one chunk; true when it
    /// rendered one.
    bool step();
    /// A synth threw: the port's synth from now on, the song started again.
    void fall_back(const std::string& why);
    /// Producer thread: takes the .sf2 `id` (nullopt, or one that does not
    /// read: the port's synth).
    void load_font(const std::optional<std::string>& id,
                   const ReadFontFn& read);
    void start(const std::string& name, bool loop);
    void stop_voice();
    /// Renders one chunk when the ring is below its target; false when it is
    /// full enough.
    bool fill();

    retroeng::audio::Mixer* mixer_;
    ReadSongFn read_song_;
    mutable std::mutex songs_mutex_;
    std::unordered_map<std::string, std::optional<formats::HmiFile>> songs_;
    std::vector<float> chunk_;
    std::thread thread_;
    mutable std::mutex gate_;
    std::condition_variable wake_;
    // Requests, under gate_.
    /// An AutoResetEvent: set by a request, consumed by the wait.
    bool wake_flag_ = false;
    std::optional<Request> request_;
    bool stop_request_ = false;
    std::optional<FontRequest> font_request_;
    /// The .sf2 last asked for, so asking again is a no-op (under gate_).
    std::optional<std::string> font_asked_;
    /// The .sf2 that last failed while it played (under gate_).
    std::optional<FailedFont> font_failed_;
    std::atomic<bool> quit_{false};

    // Producer thread state.
    std::unique_ptr<MusicSynthesizer> synth_;
    std::shared_ptr<SoundFont> font_;
    std::optional<std::string> font_id_;
    FontStamp font_stamp_;
    std::optional<Request> started_;
    /// The song to start again on the port's synth after the SoundFont synth
    /// failed.
    std::optional<Request> retry_;
    std::shared_ptr<retroeng::audio::StreamRing> ring_;
    /// Written by the producer thread, read by play() and fill(); atomic so
    /// the cross-thread read is not a data race.
    std::atomic<retroeng::audio::VoiceHandle> voice_{
        retroeng::audio::VoiceHandle::none()};
    std::optional<std::string> current_;
    std::atomic<float> volume_{default_volume};
    std::atomic<std::int64_t> underruns_{0};
};

}  // namespace skynet::audio
