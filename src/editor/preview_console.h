#pragma once

// Play > Preview's console: the game's console (DevConsole, its key and
// drawing) over the preview, with the game's session commands (cheats, give,
// pos, map, ...) and its rules (difficulty, robotai) for the preview's run.
//
//   Input --` key--> ConsoleInput --> DevConsole --> registry --> GameSession
//                      open: the game gets no keys and no mouse look

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/core/command_history.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/dev_console.h"
#include "retroeng/core/log.h"
#include "retroeng/render/bitmap_font.h"

namespace retroeng::platform {
class Input;
class Window;
}  // namespace retroeng::platform
namespace retroeng::render {
class ConsoleView;
class Renderer;
}  // namespace retroeng::render
namespace skynet::campaign {
class GameSession;
}
namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class PreviewConsole {
public:
    /// The running preview's session (asked only while a preview runs).
    using SessionOf = std::function<campaign::GameSession&()>;

    explicit PreviewConsole(SessionOf session);
    ~PreviewConsole();

    PreviewConsole(const PreviewConsole&) = delete;
    PreviewConsole& operator=(const PreviewConsole&) = delete;

    /// Draws on `renderer` in the HUD's text font of `data` (none: the console
    /// still runs, unseen).
    void attach(retroeng::render::Renderer& renderer,
                const formats::GameData& data);

    /// A frame's keys: true when the console had them (open, or opened or
    /// closed by this frame's key); the game must not read them then.
    bool frame(retroeng::platform::Input& input,
               retroeng::platform::Window* window, float seconds);

    /// Draws it over the view, `height` the target's pixels.
    void draw(int height);

    /// Shut at once, its text input let go (the preview ends).
    void shut(retroeng::platform::Window* window);

    bool open() const { return console_.is_open(); }

    /// The last typed command's first output line ("" when none).
    std::string last_output() const;

    /// Where more commands go (the Inspect overlay's).
    retroeng::commands::CommandRegistry& registry() { return registry_; }

private:
    /// difficulty, robotai: the preview's session only (the game's settings
    /// file stays as it is).
    void add_rules();
    /// map, mission, nextlevel for the preview: a map of the open mission
    /// plays as edited; another mission would play the document's file under
    /// its number, so it is refused.
    void add_routes();

    SessionOf session_;
    retroeng::LogRing output_;
    retroeng::commands::CommandHistory history_;
    retroeng::commands::CommandRegistry registry_;
    retroeng::commands::DevConsole console_;
    std::optional<retroeng::render::BitmapFont> font_;
    std::unique_ptr<retroeng::render::ConsoleView> view_;
};

}  // namespace skynet::editor
