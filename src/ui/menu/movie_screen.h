#pragma once

// Port of SkyNet.Game/Menu/MovieScreen.cs: a movie (.VID) over the whole
// screen, the 320 x 200 picture letterboxed as the menus, its sound on the
// interface bus; any press (a key, a click or tap, a pad button) skips it.
// Frames are decoded as they come due.
//
//   opened: first picture -> first tick: sound starts -> tick: clock ->
//   next() until the due frame -> draw: upload, blit
//   the end or a press -> sound stopped, file closed, pop, done()
//
// The clock follows the voice's playback position (Mixer::playback_time),
// the wall clock without one (MovieClock).

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/audio/sound.h"
#include "retroeng/audio/voice_stealing.h"
#include "ui/menu/menu_system.h"

namespace retroeng::audio {
class Mixer;
}

namespace skynet::formats {
class VidFile;
}

namespace skynet::menu {

/// A movie's time in seconds: the sound's position while it moves, the wall
/// clock when there is none (a silent movie, the voice ended or refused) or
/// it stalls (no device mixing) for stall_seconds. Before the voice's first
/// block it holds at 0; a position further ahead than the wall time allows
/// (a reused slot's last sound's) is ignored.
class MovieClock {
public:
    /// How long a voice may report one position before the wall clock takes
    /// over.
    static constexpr double stall_seconds = 0.25;

    double now() const { return now_; }

    void advance(double wall, std::optional<double> audio);

private:
    double audio_ = -1.0;
    double stalled_ = 0.0;
    double now_ = 0.0;
};

class MovieScreen final : public MenuScreen {
public:
    /// Presses in the movie's first moment do not skip it (the press that won
    /// the mission or opened the tab).
    static constexpr float arm_seconds = 0.5f;

    /// Plays `vid` (owned from here on); `mixer` null plays it silent;
    /// `done` runs once when it ends or is skipped, after the screen closed.
    MovieScreen(std::unique_ptr<formats::VidFile> vid,
                retroeng::audio::Mixer* mixer, std::function<void()> done);
    ~MovieScreen() override;

    std::string name() const override { return "movie"; }
    /// Full screen: the game below is hidden.
    bool over_game() const override { return false; }

    void opened() override;
    void tick(float seconds) override;
    /// Every input is the movie's: any new press skips it (DOS: any key),
    /// from arm_seconds on. Accept alone is the keyboard's auto-repeat (a key
    /// named no control): a held key does not skip.
    bool intercept(const MenuInput& input) override;
    void back() override;
    void draw(MenuPainter& painter) override;
    void closed() override;

    MoviePlace place = MoviePlace::Centred;

    /// The sound played instead of the file's (Future Shock's cue track,
    /// audio::MovieCues); null: the file's.
    std::shared_ptr<const retroeng::audio::Sound> soundtrack;

    /// Runs once when the movie lets go, however it closed (ended, skipped or
    /// replaced by the menus).
    std::function<void()> released;

    /// The movie has let go (ended, skipped or closed).
    bool ended() const { return ended_; }

    /// The movie shown, null once it let go.
    const formats::VidFile* vid() const { return vid_.get(); }

private:
    void start_sound();
    void end();
    void release();

    std::unique_ptr<formats::VidFile> vid_;
    retroeng::audio::Mixer* mixer_ = nullptr;
    std::function<void()> done_;
    MovieClock clock_;
    retroeng::audio::VoiceHandle voice_ = retroeng::audio::VoiceHandle::none();
    bool started_ = false;
    // The first tick came: the sound and the clock run.
    bool running_ = false;
    bool ended_ = false;
    // Seconds shown: skips count from arm_seconds on.
    double age_ = 0.0;
};

}  // namespace skynet::menu
