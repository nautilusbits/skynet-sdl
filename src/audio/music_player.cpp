#include "audio/music_player.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/prof.h"
#include "retroeng/core/thread_stack.h"
#include "core/game_zones.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "audio/music_tracks.h"

namespace skynet::audio {

using retroeng::audio::Bus;
using retroeng::audio::Mixer;
using retroeng::audio::StreamRing;
using retroeng::audio::VoiceHandle;

namespace {

std::string upper_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return result;
}

}  // namespace

MusicPlayer::MusicPlayer(Mixer& mixer, ReadSongFn read_song)
    : mixer_(&mixer),
      read_song_(std::move(read_song)),
      chunk_(static_cast<std::size_t>(chunk_frames) * 2, 0.0f) {
    mixer_->set_bus_gain(Bus::Music, volume_.load());
    thread_ = std::thread([this] { run(); });
}

MusicPlayer::MusicPlayer(Mixer& mixer, const formats::GameData& data)
    : MusicPlayer(mixer, [&data](std::string_view name) {
          return data.read_loose(name);
      }) {}

MusicPlayer::~MusicPlayer() {
    quit_.store(true);
    wake_.notify_one();
    if (thread_.joinable()) {
        thread_.join();
    }
}

std::optional<std::string> MusicPlayer::current() const {
    std::lock_guard<std::mutex> lock(gate_);
    return current_;
}

void MusicPlayer::set_volume(float value) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    volume_.store(clamped);
    mixer_->set_bus_gain(Bus::Music, clamped);
}

void MusicPlayer::play(std::string_view name, bool loop) {
    const std::string upper = upper_ascii(name);
    {
        std::lock_guard<std::mutex> lock(gate_);
        if (!request_ && !stop_request_ && current_ == upper &&
            mixer_->is_playing(voice_.load())) {
            return;
        }

        request_ = Request{upper, loop};
        stop_request_ = false;
        current_ = upper;
        wake_flag_ = true;
    }

    wake_.notify_one();
}

void MusicPlayer::play_for_map_type(int map_type) {
    play(MusicTracks::for_map_type(map_type));
}

void MusicPlayer::play_for_map(const formats::MapFile& map) {
    play(MusicTracks::for_map(map));
}

void MusicPlayer::play_title() { play(MusicTracks::title); }

void MusicPlayer::stop() {
    {
        std::lock_guard<std::mutex> lock(gate_);
        request_.reset();
        stop_request_ = true;
        current_.reset();
        wake_flag_ = true;
    }

    wake_.notify_one();
}

void MusicPlayer::use_sound_font(const std::optional<std::string>& id,
                                 ReadFontFn read, FontStamp stamp,
                                 FontAsk ask) {
    {
        std::lock_guard<std::mutex> lock(gate_);
        if (ask == FontAsk::Pick) {
            font_failed_.reset();
        }
        // The same failed file again: settings changes do not reload it.
        if (font_failed_ && id && font_failed_->id == *id &&
            font_failed_->stamp == stamp) {
            return;
        }
        if (id == font_asked_) {
            return;
        }

        font_asked_ = id;
        font_request_ = FontRequest{id, std::move(read), stamp};
        wake_flag_ = true;
    }

    wake_.notify_one();
}

void MusicPlayer::run() {
    retroeng::keep_crash_stack();
    while (!quit_.load()) {
        bool busy = false;
        // Nothing a user .sf2 does may end the music thread: the song starts
        // again on the port's synth.
        try {
            const auto zone =
                retroeng::Prof::zone(devtools::GameZones::music_synth);
            busy = step();
        } catch (const std::exception& error) {
            fall_back(error.what());
        } catch (...) {
            fall_back("unknown error");
        }

        if (busy) {
            continue;
        }

        std::unique_lock<std::mutex> lock(gate_);
        wake_.wait_for(lock, std::chrono::milliseconds(ring_ ? 5 : 100),
                       [this] { return wake_flag_ || quit_.load(); });
        wake_flag_ = false;
    }

    stop_voice();
}

void MusicPlayer::fall_back(const std::string& why) {
    retroeng::Log::error("Music", "Music synth failed (" + why +
                                      "); the port's synth plays");
    // A font in use failed (playing, or starting a song): the song starts
    // again on the port's synth.
    const bool font_failed = font_ && font_id_;
    retry_ = font_failed ? started_ : std::nullopt;
    stop_voice();
    font_.reset();
    synth_.reset();
    // The failed font is asked for again when it is picked or its file
    // changes (see use_sound_font).
    {
        std::lock_guard<std::mutex> lock(gate_);
        if (font_failed) {
            font_failed_ = FailedFont{*font_id_, font_stamp_};
        }
        font_asked_.reset();
    }
    font_id_.reset();

    // This runs in the thread's catch: nothing may escape it.
    try {
        synth_ = std::make_unique<MidiSynth>(mixer_->sample_rate());
    } catch (const std::exception& error) {
        retroeng::Log::error("Music", std::string("No music synth (") +
                                          error.what() + ")");
    } catch (...) {
        retroeng::Log::error("Music", "No music synth");
    }
}

bool MusicPlayer::step() {
    std::optional<Request> request;
    bool stop_requested = false;
    std::optional<FontRequest> font;
    {
        std::lock_guard<std::mutex> lock(gate_);
        request = std::move(request_);
        request_.reset();
        stop_requested = stop_request_;
        stop_request_ = false;
        font = std::move(font_request_);
        font_request_.reset();
    }

    if (quit_.load()) {
        return false;
    }

    if (stop_requested) {
        stop_voice();
    }

    // Another .sf2: the playing song is silenced while the file loads, then
    // starts again through it.
    if (font && font->id != font_id_) {
        const std::optional<Request> again =
            ring_ ? started_ : std::optional<Request>{};
        stop_voice();
        font_stamp_ = font->stamp;
        load_font(font->id, font->read);
        if (!request) {
            request = again;
        }
    }

    if (!request) {
        request = retry_;
    }
    retry_.reset();
    if (request) {
        start(request->name, request->loop);
    }

    return ring_ && fill();
}

void MusicPlayer::load_font(const std::optional<std::string>& id,
                            const ReadFontFn& read) {
    // The old bank goes first (its synth holds it too): two large ones are
    // never held at once.
    font_.reset();
    font_id_ = id;
    synth_ = std::make_unique<MidiSynth>(mixer_->sample_rate());
    if (!id || !read) {
        return;
    }

    // Any failure of a user file (a bad path, a bank that does not parse)
    // must not end the music thread.
    try {
        const std::optional<std::vector<std::uint8_t>> bytes = read();
        if (quit_.load()) {
            return;
        }

        if (!bytes) {
            retroeng::Log::warn("Music", "SoundFont " + *id +
                                             " not found or too large; music "
                                             "plays the port's synth");
            return;
        }

        font_ = SoundFontSynth::parse(*bytes);
        retroeng::Log::info("Music", "SoundFont " + *id);
    } catch (const std::exception& error) {
        retroeng::Log::warn("Music", "SoundFont " + *id + " does not read (" +
                                         error.what() +
                                         "); music plays the port's synth");
    } catch (...) {
        retroeng::Log::warn("Music", "SoundFont " + *id +
                                         " does not read; music plays the "
                                         "port's synth");
    }
}

void MusicPlayer::start(const std::string& name, bool loop) {
    stop_voice();
    const formats::HmiFile* parsed = song(name);
    if (parsed == nullptr) {
        std::lock_guard<std::mutex> lock(gate_);
        current_.reset();
        return;
    }

    // Set first: a synth that fails to start retries this song.
    started_ = Request{name, loop};
    // A fresh synth: the instruments it built are cheap to rebuild, and no
    // voice of the old song rings into the new one.
    if (font_) {
        synth_ = std::make_unique<SoundFontSynth>(font_, mixer_->sample_rate());
    } else {
        synth_ = std::make_unique<MidiSynth>(mixer_->sample_rate());
    }
    synth_->set_loop(loop);
    synth_->play(*parsed);
    ring_ = std::make_shared<StreamRing>(
        static_cast<int>(ring_seconds * mixer_->sample_rate()),
        mixer_->sample_rate());
    while (fill()) {
    }

    voice_.store(mixer_->play_stream(ring_, 1.0f,
                                     std::numeric_limits<int>::max(),
                                     Bus::Music));
}

void MusicPlayer::stop_voice() {
    // The stop is queued: the mixer keeps the ring until the voice ended.
    mixer_->stop(voice_.load());
    voice_.store(VoiceHandle::none());
    ring_.reset();
}

bool MusicPlayer::fill() {
    if (!synth_) {
        return false;
    }

    StreamRing& ring = *ring_;
    const int target =
        static_cast<int>(target_seconds * ring.sample_rate());
    const int queued = ring.count();
    if (queued >= target || ring.capacity() - queued < chunk_frames) {
        return false;
    }

    if (queued == 0 && !voice_.load().is_none()) {
        underruns_.fetch_add(1);
    }

    synth_->render(chunk_.data(), chunk_.size());
    ring.push(chunk_.data(), chunk_.size());
    return true;
}

const formats::HmiFile* MusicPlayer::song(std::string_view name) {
    const std::string key = upper_ascii(name);
    std::lock_guard<std::mutex> lock(songs_mutex_);
    auto found = songs_.find(key);
    if (found == songs_.end()) {
        std::optional<formats::HmiFile> parsed;
        if (read_song_) {
            if (std::optional<std::vector<std::uint8_t>> bytes = read_song_(name)) {
                parsed = formats::HmiFile::parse(*bytes);
            }
        }

        found = songs_.emplace(key, std::move(parsed)).first;
    }

    const std::optional<formats::HmiFile>& cached = found->second;
    return cached ? &*cached : nullptr;
}

}  // namespace skynet::audio
