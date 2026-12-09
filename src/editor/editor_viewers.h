#pragma once

// The data set's model, sprite and sound viewers and music player with the
// editor's audio, made on first use and made again for another data set (C#
// _modelViewer, GameAssets' SpriteView/SoundView/MusicView, _audio).

#include <memory>

namespace skynet {
class Level;
}
namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class EditorAudio;
class EditorSession;
class EditorWindow;
class ModelViewer;
class ModelViewerHost;
class MusicViewer;
class SoundViewer;
class SoundViewerHost;
class SpriteViewer;
class SpriteViewerHost;
struct EditorOptions;

class EditorViewers {
public:
    EditorViewers(const EditorOptions& options, EditorSession& session,
                  EditorWindow& window, ModelViewerHost& model_host,
                  SoundViewerHost& sound_host, SpriteViewerHost& sprite_host);
    ~EditorViewers();

    EditorViewers(const EditorViewers&) = delete;
    EditorViewers& operator=(const EditorViewers&) = delete;

    /// The data set's model viewer, made on first use with its mod commands
    /// registered; null without a renderer.
    ModelViewer* model_viewer();
    /// The data set's sprite viewer, made on first use.
    SpriteViewer* sprite_viewer();
    SoundViewer* sound_viewer();
    MusicViewer* music_viewer();
    /// The editor's audio output, made on first use: muted offscreen.
    EditorAudio& audio();

    /// The ones made already; null: not yet.
    ModelViewer* made_model_viewer() const { return model_viewer_.get(); }
    SoundViewer* made_sound_viewer() const { return sound_viewer_.get(); }
    EditorAudio* made_audio() const { return audio_.get(); }

private:
    /// Releases them when the data set is not the one they were made for.
    void for_data();
    /// Lets go of the viewers and the audio.
    void release();
    /// The audio and the sound and music viewers, their commands registered.
    void make_sounds();

    const EditorOptions& options_;
    EditorSession& session_;
    EditorWindow& window_;
    ModelViewerHost& model_host_;
    SoundViewerHost& sound_host_;
    SpriteViewerHost& sprite_host_;
    std::unique_ptr<ModelViewer> model_viewer_;
    std::unique_ptr<SpriteViewer> sprite_viewer_;
    std::unique_ptr<SoundViewer> sound_viewer_;
    std::unique_ptr<MusicViewer> music_viewer_;
    std::unique_ptr<EditorAudio> audio_;
    /// The data set the viewers and the audio were made for (another data set
    /// makes them again).
    formats::GameData* made_for_ = nullptr;
};

}  // namespace skynet::editor
