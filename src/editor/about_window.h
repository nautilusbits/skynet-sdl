#pragma once

// Help > About: a small fixed window in the middle, the game's title art (the
// player's data) darkened, the editor's name and the versions.

#include <optional>

#include "retroeng/render/handles.h"
#include "editor/about_box.h"

namespace retroeng::commands {
class CommandRegistry;
}
struct ImDrawList;
struct ImVec2;

namespace skynet::editor {

class EditorPrefs;
class EditorSession;
class EditorWindow;

class AboutWindow {
public:
    AboutWindow(EditorSession& session, EditorWindow& window,
                const EditorPrefs& prefs);

    /// Help > About: a small fixed window in the middle, the splash's banner
    /// and the facts a bug report needs.
    void draw();
    void register_commands(retroeng::commands::CommandRegistry& commands);

    void open() { about_.show(); }

private:
    /// The title art's texture and its size in pixels.
    struct TitleTexture {
        retroeng::render::TextureHandle handle;
        int width = 0;
        int height = 0;
    };

    void body();
    /// The title art over [min, max], cropped to keep its shape, and a black
    /// veil of `shade`.
    void title_banner(ImDrawList* list, const ImVec2& min, const ImVec2& max,
                      float shade);
    /// The title art as a texture (made once; nullopt when the data lacks it).
    const std::optional<TitleTexture>& title_texture();

    EditorSession& session_;
    EditorWindow& window_;
    const EditorPrefs& prefs_;
    AboutBox about_;
    std::optional<TitleTexture> title_art_;
    bool title_tried_ = false;
};

}  // namespace skynet::editor
