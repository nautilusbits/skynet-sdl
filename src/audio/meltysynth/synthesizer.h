#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Synthesizer, SynthesizerSettings' defaults and
// VoiceCollection. Left out of MeltySynth: MidiFile, MidiFileSequencer, the
// audio renderer extensions and the SoundFont info strings (the game
// sequences the songs itself).
//
//   MIDI message --> Channel state / Voice start
//   render: every 64 frames  voices --> dry mix + chorus + reverb --> L / R
//
// Not thread-safe: messages and rendering on one thread.

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <vector>

#include "audio/meltysynth/channel.h"
#include "audio/meltysynth/effects.h"
#include "audio/meltysynth/sound_font.h"
#include "audio/meltysynth/voice.h"

namespace skynet::audio::meltysynth {

enum class NoteStop { Release, Immediate };

class Synthesizer {
public:
    static constexpr int channel_count = 16;
    static constexpr int percussion_channel = 9;
    static constexpr int block_size = 64;
    static constexpr int max_polyphony = 64;
    static constexpr int min_rate = 16000;
    static constexpr int max_rate = 192000;

    /// `font` must outlive the synthesizer. Throws std::invalid_argument for
    /// a rate outside 16000-192000 Hz.
    Synthesizer(const SoundFont& font, int sample_rate);

    void process_midi_message(int channel, int command, int data1, int data2);
    void note_off(int channel, int key);
    void note_on(int channel, int key, int velocity);
    void note_off_all(NoteStop how);
    void note_off_all(int channel, NoteStop how);
    void reset_all_controllers(int channel);
    void reset();

    /// `frames` samples to each side.
    void render(float* left, float* right, std::size_t frames);

    float master_volume() const { return master_volume_; }
    void set_master_volume(float v) { master_volume_ = v; }

private:
    /// Voices kept for reuse; the first `active_` sound.
    class Voices {
    public:
        Voices(VoiceClock clock, int min_duration);
        Voice* request(const InstrumentRegion& region, int channel);
        /// Renders each voice's block, dropping those that ended.
        void process(const std::vector<Channel>& channels);
        void clear() { active_ = 0; }
        Voice* const* begin() const { return all_.data(); }
        Voice* const* end() const { return all_.data() + active_; }

    private:
        std::vector<std::unique_ptr<Voice>> owned_;
        std::vector<Voice*> all_;
        std::size_t active_ = 0;
    };

    void render_block();
    void write_block(float previous, float current, const float* source,
                     float* destination) const;
    const Preset& preset_for(const Channel& channel) const;

    const SoundFont& font_;
    int sample_rate_;
    std::unordered_map<int, const Preset*> presets_;
    const Preset* default_preset_ = nullptr;
    std::vector<Channel> channels_;
    Voices voices_;
    std::vector<float> block_left_;
    std::vector<float> block_right_;
    float inverse_block_ = 1.0f / block_size;
    std::size_t block_read_ = block_size;
    float master_volume_ = 0.5f;

    Reverb reverb_;
    std::vector<float> reverb_input_;
    std::vector<float> reverb_left_;
    std::vector<float> reverb_right_;
    Chorus chorus_;
    std::vector<float> chorus_in_left_;
    std::vector<float> chorus_in_right_;
    std::vector<float> chorus_left_;
    std::vector<float> chorus_right_;
};

}  // namespace skynet::audio::meltysynth
