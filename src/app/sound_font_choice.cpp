#include "app/sound_font_choice.h"

#include <cstdint>
#include <utility>
#include <vector>

#include "audio/music_player.h"
#include "audio/sound_fonts.h"
#include "settings/menu_settings.h"

namespace skynet::app {

void SoundFontChoice::set_folder(std::string folder) {
    folder_ = std::move(folder);
}

void SoundFontChoice::apply(audio::MusicPlayer& music,
                            const settings::MenuSettings& settings) {
    if (settings.music_synth != audio::MusicSynth::SoundFont) {
        applied_.reset();
        music.use_sound_font(std::nullopt, [] {
            return std::optional<std::vector<std::uint8_t>>{};
        });
        return;
    }

    using audio::FontAsk;
    using audio::SoundFonts;
    const std::string id = settings.sound_font;
    const std::string dir = folder_;
    // Another font, or SOUNDFONT turned on: the user picked it.
    const FontAsk ask =
        applied_ == id ? FontAsk::Setting : FontAsk::Pick;
    applied_ = id;
    music.use_sound_font(id, [id, dir] {
        if (auto bytes = SoundFonts::read(dir, id)) {
            return bytes;
        }
        const std::vector<std::string> found = SoundFonts::scan(dir);
        return found.empty() ? std::optional<std::vector<std::uint8_t>>{}
                             : SoundFonts::read(dir, found.front());
    }, SoundFonts::stamp(dir, id), ask);
}

}  // namespace skynet::app
