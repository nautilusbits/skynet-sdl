#pragma once

// Port of SkyNet.Edit/SoundViewer.cs: the Assets panel's sound viewer (T4): a
// sample's format, waveform and playback, the mod's replacement (the one the
// game plays) with the original a toggle away, and what plays it.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/audio/sound.h"
#include "retroeng/core/math.h"
#include "data/table_rows.h"
#include "editor/editor_audio.h"
#include "editor/play_key.h"
#include "editor/sound_usage.h"

namespace skynet::editor {

/// What the sound viewer asks the editor: the audio, the save mod, the
/// actions.
class SoundHost {
public:
    virtual ~SoundHost() = default;

    virtual EditorAudio& audio() = 0;

    /// The mod "Replace in mod..." writes into; none: none chosen.
    virtual std::optional<std::string> save_mod() = 0;

    /// Asks for a .wav and makes it `sample`'s replacement in the save mod.
    virtual void replace_sound(std::string_view sample) = 0;

    /// The `sounds` row of `sample` as the Tables grid has it; none: no row.
    virtual std::optional<data::SoundEventRow> settings(
        std::string_view sample) = 0;

    /// Adds (when missing) and shows `sample`'s `sounds` row in the Tables
    /// window.
    virtual void edit_settings(std::string_view sample) = 0;
};

class SoundViewer : public Playback {
public:
    static constexpr int wave_columns = 512;
    static constexpr float uses_height = 120.0f;
    static constexpr float progress_width = 220.0f;

    explicit SoundViewer(SoundHost& host) : host_(&host) {}

    /// The sample shown; empty: none.
    const std::string& sample() const { return sample_; }

    /// Whether the mod's replacement is shown and played (else the original).
    bool shows_mod() const;

    /// Shows `sample`, `original` its archive bytes.
    void select(const std::string& sample,
                const std::vector<std::uint8_t>& original);

    /// Reads the mods' replacement again (one was written or taken back).
    void refresh();

    /// Whether the sample shown (the mod's or the original) is playing.
    bool playing() const override;

    /// Plays the sample shown from its start, or stops it.
    void toggle_play() override;

    void draw();

    /// A sound's peak level per column, over its channels.
    static std::vector<float> peaks(const retroeng::audio::Sound& sound);

    /// "11025 Hz, 8-bit mono, 0.84 s".
    static std::string describe(const SampleFormat& format);

private:
    struct Clip {
        std::shared_ptr<const retroeng::audio::Sound> sound;
        SampleFormat format;
        std::vector<float> wave;
    };

    const Clip* shown() const;

    void header(const std::string& sample, const Clip& original);
    /// Play/stop and the bar of how far the voice is.
    void playback(const Clip& clip);
    /// "Replace in mod...", "Edit sound settings" and the row's values.
    void actions(const std::string& sample);
    void uses();
    /// The peaks, and the playhead while the clip plays.
    void waveform(const Clip& clip, const retroeng::Vec2& size);

    static std::optional<Clip> clip_of(const std::string& name,
                                       const std::vector<std::uint8_t>& bytes);

    SoundHost* host_;
    std::string sample_;
    std::optional<Clip> original_;
    std::optional<Clip> modded_;
    std::string mod_origin_;
    std::vector<SoundUse> uses_;
    bool hear_original_ = false;
};

}  // namespace skynet::editor
