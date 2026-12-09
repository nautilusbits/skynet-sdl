// Port of SkyNet.Game/Menu/MovieScreen.cs.

#include "ui/menu/movie_screen.h"

#include <utility>

#include "retroeng/audio/mixer.h"
#include "formats/vid_file.h"
#include "ui/menu/menu_painter.h"

namespace skynet::menu {

namespace {

// What the briefing's movie is drawn over (FUN_0012dcad's picture, string at
// 0x4de91).
constexpr std::string_view briefing_backdrop = "FAKEHEAD.IMG";

// The movie's PCM: 8-bit, one channel.
constexpr int pcm_bits = 8;
constexpr int pcm_channels = 1;

}  // namespace

void MovieClock::advance(double wall, std::optional<double> audio) {
    if (!audio) {
        now_ += wall;
        return;
    }

    // Until the mixer takes a voice's start it reports the position its slot's
    // last sound stopped at (#88: a level's sound, a skipped movie's): a leap
    // past the wall time is that, not the movie's, and is not followed.
    const bool leap = *audio > now_ + wall + stall_seconds;
    if (*audio != audio_ && !leap) {
        audio_ = *audio;
        stalled_ = 0.0;
        now_ = *audio;
        return;
    }

    stalled_ += wall;
    if (stalled_ > stall_seconds) {
        now_ += wall;
    }
}

MovieScreen::MovieScreen(std::unique_ptr<formats::VidFile> vid,
                         retroeng::audio::Mixer* mixer,
                         std::function<void()> done)
    : vid_(std::move(vid)), mixer_(mixer), done_(std::move(done)) {}

// A screen never opened (or the menus torn down): the voice stops, no
// callbacks run.
MovieScreen::~MovieScreen() {
    if (mixer_ != nullptr && !voice_.is_none()) {
        mixer_->stop(voice_);
    }
}

void MovieScreen::opened() {
    if (started_ || !vid_) {
        return;
    }

    started_ = true;
    vid_->next();
}

void MovieScreen::tick(float seconds) {
    if (ended_ || !vid_) {
        return;
    }

    // Pushed before a load (a briefing's autoplay, a won mission's movie):
    // the sound starts on the first frame after it, and that frame's time
    // (the load's) is not the movie's.
    if (!running_) {
        running_ = true;
        start_sound();
        return;
    }

    age_ += static_cast<double>(seconds);
    // The pictures follow the sound's position; the wall clock without one.
    std::optional<double> audio;
    if (mixer_ != nullptr && !voice_.is_none() && mixer_->is_playing(voice_)) {
        audio = mixer_->playback_time(voice_);
    }
    clock_.advance(static_cast<double>(seconds), audio);
    while (vid_->frame() + 1 < vid_->frame_count() &&
           clock_.now() >= vid_->frame_time(vid_->frame() + 1)) {
        vid_->next();
    }

    if (clock_.now() >= vid_->seconds()) {
        end();
    }
}

void MovieScreen::start_sound() {
    if (mixer_ == nullptr) {
        return;
    }

    if (!soundtrack) {
        if (vid_->audio_rate() == 0) {
            return;
        }
        soundtrack = std::make_shared<const retroeng::audio::Sound>(
            retroeng::audio::Sound::from_pcm(
                vid_->audio().data(), vid_->audio().size(), pcm_channels,
                vid_->audio_rate(), pcm_bits,
                retroeng::audio::Looping::Once));
    }

    // The mixer keeps the sound until the voice ended.
    voice_ = mixer_->play(soundtrack, 1.0f, 0.0f, 1.0f, 0,
                          retroeng::audio::Bus::Interface);
}

bool MovieScreen::intercept(const MenuInput& input) {
    const bool key = !input.control.empty() && input.wheel == 0.0f;
    if (age_ >= arm_seconds &&
        (key || input.click || !input.pad_control.empty())) {
        end();
    }

    return true;
}

void MovieScreen::back() { end(); }

void MovieScreen::draw(MenuPainter& p) {
    if (ended_ || !vid_) {
        return;
    }

    // Shorter movies (the SEQs are 186 high) sit centred on the black
    // screen, a briefing's under its tab bar.
    p.fill_window(MenuPainter::black);
    int top = (MenuFrame::screen_height - vid_->height()) / 2;
    if (place == MoviePlace::Briefing) {
        p.image(briefing_backdrop, MenuLayout::brief_palette, 0, 0);
        top = MenuLayout::brief_picture.y;
    }

    p.picture(vid_->pixels(), LayoutSize{vid_->width(), vid_->height()},
              vid_->palette(),
              Rect{0, top, MenuFrame::screen_width, vid_->height()});
}

void MovieScreen::closed() {
    if (ended_) {
        return;
    }

    // Closed from outside (the menus replaced): no done(), the caller's flow
    // was replaced too; released still runs.
    ended_ = true;
    release();
}

void MovieScreen::end() {
    if (ended_) {
        return;
    }

    ended_ = true;
    release();
    // The pop may delete this screen: done() is taken first.
    std::function<void()> done = std::move(done_);
    if (menu().current() == this) {
        menu().pop();
    }

    if (done) {
        done();
    }
}

void MovieScreen::release() {
    if (mixer_ != nullptr && !voice_.is_none()) {
        mixer_->stop(voice_);
    }

    voice_ = retroeng::audio::VoiceHandle::none();
    vid_.reset();
    if (released) {
        std::function<void()> call = std::move(released);
        call();
    }
}

}  // namespace skynet::menu
