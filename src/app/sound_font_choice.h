#pragma once

// MUSIC = SOUNDFONT: the setting's .sf2, else the first in soundfonts/ beside
// the game (as mods/, not a mod; read on the music thread); ORIGINAL, or no
// .sf2 at all: the port's synth.

#include <optional>
#include <string>

namespace skynet::audio {
class MusicPlayer;
}
namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::app {

class SoundFontChoice {
public:
    /// The .sf2 banks' folder.
    void set_folder(std::string folder);
    const std::string& folder() const noexcept { return folder_; }

    void apply(audio::MusicPlayer& music,
               const settings::MenuSettings& settings);

private:
    std::string folder_;
    /// The .sf2 last asked of the music player; nullopt when MUSIC is not
    /// SOUNDFONT (a change of it is the user's pick).
    std::optional<std::string> applied_;
};

}  // namespace skynet::app
