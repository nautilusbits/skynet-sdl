#include "editor/editor_viewers.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "editor/editor_audio.h"
#include "editor/editor_options.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/model_viewer.h"
#include "editor/model_viewer_host.h"
#include "editor/music_viewer.h"
#include "editor/sound_viewer.h"
#include "editor/sound_viewer_host.h"
#include "editor/sprite_viewer.h"
#include "editor/sprite_viewer_host.h"
#include "formats/game_data.h"

namespace skynet::editor {

EditorViewers::EditorViewers(const EditorOptions& options,
                             EditorSession& session, EditorWindow& window,
                             ModelViewerHost& model_host,
                             SoundViewerHost& sound_host,
                             SpriteViewerHost& sprite_host)
    : options_(options),
      session_(session),
      window_(window),
      model_host_(model_host),
      sound_host_(sound_host),
      sprite_host_(sprite_host) {}

EditorViewers::~EditorViewers() = default;

void EditorViewers::release() {
    // The sprite viewer holds the model viewer; the music viewer the audio.
    sprite_viewer_.reset();
    sound_viewer_.reset();
    music_viewer_.reset();
    if (model_viewer_) {
        model_viewer_->release();
    }
    model_viewer_.reset();
    audio_.reset();
}

void EditorViewers::for_data() {
    if (made_for_ == session_.data()) {
        return;
    }
    release();
    made_for_ = session_.data();
}

ModelViewer* EditorViewers::model_viewer() {
    if (window_.renderer() == nullptr) {
        return nullptr;
    }
    for_data();
    if (!model_viewer_) {
        model_viewer_ = std::make_unique<ModelViewer>(*window_.renderer(),
                                                      *session_.data());
        model_host_.attach(*model_viewer_);
    }
    return model_viewer_.get();
}

SpriteViewer* EditorViewers::sprite_viewer() {
    for_data();
    if (!sprite_viewer_) {
        sprite_viewer_ =
            std::make_unique<SpriteViewer>(sprite_host_, model_viewer());
        sprite_host_.register_commands();
    }
    return sprite_viewer_.get();
}

SoundViewer* EditorViewers::sound_viewer() {
    for_data();
    if (!sound_viewer_) {
        make_sounds();
    }
    return sound_viewer_.get();
}

MusicViewer* EditorViewers::music_viewer() {
    for_data();
    if (!music_viewer_) {
        make_sounds();
    }
    return music_viewer_.get();
}

EditorAudio& EditorViewers::audio() {
    for_data();
    if (!audio_) {
        audio_ = std::make_unique<EditorAudio>(
            options_.offscreen ? retroeng::audio::Output::Muted
                               : retroeng::audio::Output::Speakers,
            [this](std::string_view name)
                -> std::optional<std::vector<std::uint8_t>> {
                return session_.data()->read_loose(name);
            });
    }
    return *audio_;
}

void EditorViewers::make_sounds() {
    for_data();
    audio();
    if (!sound_viewer_) {
        sound_viewer_ = std::make_unique<SoundViewer>(sound_host_);
    }
    if (!music_viewer_) {
        music_viewer_ = std::make_unique<MusicViewer>(audio());
    }
    sound_host_.register_commands();
}

}  // namespace skynet::editor
