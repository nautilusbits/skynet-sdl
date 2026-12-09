#include "editor/editor_audio.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "retroeng/audio/bus.h"
#include "retroeng/audio/mixer.h"
#include "retroeng/audio/sound.h"

namespace skynet::editor {

EditorAudio::EditorAudio(retroeng::audio::Output output, ReadSong read_song)
    : output_(output), read_song_(std::move(read_song)) {}

EditorAudio::~EditorAudio() { dispose(); }

retroeng::audio::AudioDevice& EditorAudio::device() {
    if (!device_) {
        device_ = std::make_unique<retroeng::audio::AudioDevice>(output_);
    }
    return *device_;
}

audio::MusicPlayer& EditorAudio::music() {
    if (!music_) {
        music_ =
            std::make_unique<audio::MusicPlayer>(device().mixer(),
                                                       read_song_);
    }
    return *music_;
}

bool EditorAudio::audible() { return device().is_open(); }

void EditorAudio::tick(double now, float delta) {
    now_ = now;
    if (device_) {
        device_->update(delta);
    }
}

void EditorAudio::play(std::shared_ptr<const retroeng::audio::Sound> sound) {
    stop();
    if (!sound) {
        return;
    }
    voice_ = device().mixer().play(sound, 1.0f, 0.0f, 1.0f, 0,
                                   retroeng::audio::Bus::Interface);
    playing_ = std::move(sound);
    started_ = now_;
}

void EditorAudio::stop() {
    if (device_ && !voice_.is_none()) {
        device_->mixer().stop(voice_);
    }
    voice_ = retroeng::audio::VoiceHandle::none();
    playing_.reset();
}

std::optional<EditorAudio::Playing> EditorAudio::sample() {
    if (!playing_ || !device_ ||
        !device_->mixer().is_playing(voice_)) {
        return std::nullopt;
    }

    const double seconds =
        playing_->sample_rate() > 0
            ? static_cast<double>(playing_->frames()) /
                  static_cast<double>(playing_->sample_rate())
            : 0.0;
    return Playing{playing_,
                   seconds > 0.0
                       ? static_cast<float>(std::clamp(
                             (now_ - started_) / seconds, 0.0, 1.0))
                       : 1.0f};
}

const formats::HmiFile* EditorAudio::song(std::string_view name) {
    return music().song(name);
}

void EditorAudio::play_song(std::string_view song) {
    music().play(song);
    song_started_ = now_;
}

void EditorAudio::stop_song() {
    if (music_) {
        music_->stop();
    }
}

std::optional<EditorAudio::SongAt> EditorAudio::song_at() {
    if (!music_) {
        return std::nullopt;
    }
    const std::optional<std::string> current = music_->current();
    if (!current) {
        return std::nullopt;
    }
    const formats::HmiFile* hmi = song(*current);
    if (hmi == nullptr || hmi->rate() <= 0) {
        return std::nullopt;
    }

    const double length =
        static_cast<double>(hmi->length()) / static_cast<double>(hmi->rate());
    const double elapsed = now_ - song_started_;
    return SongAt{*current,
                  length > 0.0 ? std::fmod(elapsed, length) : elapsed};
}

void EditorAudio::dispose() {
    music_.reset();
    device_.reset();
    voice_ = retroeng::audio::VoiceHandle::none();
    playing_.reset();
}

}  // namespace skynet::editor
