#pragma once

// The player's game settings in Play > Preview, read only: the keys, gamepad
// buttons and mouse he set in the game. The game's file is never written.
//
//   skynet-cpp-settings.json --load--> MenuSettings --apply--> preview Input

#include <optional>
#include <string>

namespace retroeng::platform {
class Input;
}
namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::editor {

struct EditorOptions;

namespace preview_settings {

/// The game's settings file a preview reads: --game-settings, else the
/// game's own; none offscreen (a test's run keeps the defaults).
std::optional<std::string> path(const EditorOptions& options);

/// The settings at `path` (the defaults when there is none, or no file).
settings::MenuSettings load(const std::optional<std::string>& path);

/// `settings`' keys, buttons and mouse into `input`, whose actions are the
/// game's (CampaignControls).
void apply(const settings::MenuSettings& settings,
           retroeng::platform::Input& input);

}  // namespace preview_settings

}  // namespace skynet::editor
