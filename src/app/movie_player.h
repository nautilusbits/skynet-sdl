#pragma once

// Port of SkyNet.App/AppHost.Movies.cs: the data folder's movies full screen:
// the opening, Future Shock's BEGIN, a won mission's, the campaign's end, the
// idle title's credits and the menus' briefings.
//
//   won(SEQnn) -> start_mission -> play_won -> the next mission's briefing
//                 campaign_end -> the last SEQnn -> CREDITS / END -> the title

#include <functional>
#include <string>

#include "gameplay/campaign/win_movie_slot.h"

namespace retroeng::audio {
class Mixer;
}
namespace retroeng::commands {
class CommandRegistry;
class DevConsole;
}  // namespace retroeng::commands
namespace retroeng::platform {
class Window;
}
namespace skynet::audio {
class SoundBank;
}
namespace skynet::campaign {
class GameSession;
}
namespace skynet::formats {
class GameData;
}
namespace skynet::menu {
class MenuSystem;
struct MenuInput;
enum class MoviePlace;
}  // namespace skynet::menu
namespace skynet::missions {
struct Mission;
}

namespace skynet::app {

struct Options;

class MoviePlayer {
public:
    /// What a movie plays through; the functions give the moment's (a data set
    /// switch changes them).
    struct Stage {
        const Options& options;
        menu::MenuSystem& menu;
        retroeng::platform::Window& window;
        /// Null: no sound.
        retroeng::audio::Mixer* mixer = nullptr;
        std::function<formats::GameData&()> data;
        std::function<campaign::GameSession&()> session;
        std::function<audio::SoundBank*()> sounds;
        /// The campaign's movies play in a player's own game only: never under
        /// a demo, a recording, a capture or a deathmatch.
        std::function<bool()> allowed;
        std::function<void()> quit_to_title;
    };

    explicit MoviePlayer(Stage stage);

    /// Program start, over the title (FUN_0011c900 0x11c95f); not in
    /// scripted or offscreen runs.
    void play_opening();
    /// A new game: Future Shock's campaign opens with BEGIN (0x11cb23), then
    /// `start` (the mission starts).
    void start_new_game(const missions::Mission& mission,
                        std::function<void()> start);
    /// The BRIEFING tab's SEQnn under the tab bar.
    void play_briefing(const std::string& name, menu::MoviePlace place);

    /// A mission was won: its movie waits for the next start.
    void won(const missions::Mission& mission);
    /// The game was left: the won movie belongs to no mission now.
    void drop_won() { won_.drop(); }
    /// The won mission's movie (0x11cff8; WinMovieSlot::take), then `then`
    /// (the next mission's briefing).
    void play_won(campaign::MissionStart start, std::function<void()> then);
    /// The campaign's end (0x11d043): the last won movie, CREDITS (Future
    /// Shock: END), the title.
    void campaign_end();

    /// The title left alone ~20 s plays the credits (FUN_0011e27c 0x11e30c).
    void idle_title(const menu::MenuInput& input, float seconds);
    /// The console's `movie NAME`.
    void register_command(retroeng::commands::CommandRegistry& commands,
                          retroeng::commands::DevConsole& console);

private:
    /// Plays a movie of the data folder by name (OPENING, SEQ10...), then
    /// runs `then`; a movie that is missing or does not parse runs it at
    /// once. False then.
    bool play(const std::string& name, std::function<void()> then = {});
    bool play(const std::string& name, std::function<void()> then,
              menu::MoviePlace place);

    Stage stage_;
    campaign::WinMovieSlot won_;
    /// Seconds on the title with no input.
    double title_idle_ = 0.0;
};

}  // namespace skynet::app
