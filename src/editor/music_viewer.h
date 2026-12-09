#pragma once

// Port of SkyNet.Edit/MusicViewer.cs: the Assets panel's music player (T4): an
// HMI song (T*.HMI, TITLE.HMI) through the game's MusicPlayer and MIDI synth,
// looping, with its length, tracks and what plays it.

#include <string>
#include <string_view>
#include <vector>

#include "editor/editor_audio.h"
#include "editor/play_key.h"

namespace skynet::editor {

/// Which maptypes play a song (MusicTracks::by_map_type()), and whether it is
/// the menus'.
class MusicUsage {
public:
    /// "maptype 0, maptype 2" / "the menus"; empty when nothing plays it.
    static std::vector<std::string> uses(std::string_view song);
};

class MusicViewer : public Playback {
public:
    static constexpr float progress_width = 260.0f;

    explicit MusicViewer(EditorAudio& audio) : audio_(&audio) {}

    /// The song shown (the last one drawn); empty: none.
    const std::string& song() const { return song_; }

    /// Whether the song shown is playing.
    bool playing() const override;

    /// Plays the song shown from its start, or stops it.
    void toggle_play() override;

    void draw(std::string_view song);

    /// "3:12".
    static std::string time_text(double seconds);

private:
    EditorAudio* audio_;
    std::string song_;
};

}  // namespace skynet::editor
