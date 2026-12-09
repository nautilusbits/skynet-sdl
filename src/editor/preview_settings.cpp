#include "editor/preview_settings.h"

#include "retroeng/platform/bindings.h"
#include "retroeng/platform/input.h"
#include "editor/editor_options.h"
#include "settings/menu_settings.h"

namespace skynet::editor::preview_settings {

std::optional<std::string> path(const EditorOptions& options) {
    if (options.game_settings) {
        return options.game_settings;
    }
    if (options.offscreen) {
        return std::nullopt;
    }
    return settings::SettingsStore::default_path();
}

settings::MenuSettings load(const std::optional<std::string>& path) {
    // SettingsStore::load only reads: defaults when absent or foreign.
    if (!path) {
        return {};
    }
    return settings::SettingsStore::load(*path);
}

void apply(const settings::MenuSettings& settings,
           retroeng::platform::Input& input) {
    // As the game's start does (AppHost::wire_bindings, apply_look): an
    // action the file lacks keeps its default keys.
    retroeng::platform::InputBindings bindings(input);
    retroeng::platform::Rebind::restore(bindings, settings.bindings);
    retroeng::platform::PadRebind::restore(bindings, settings.pad_bindings);
    settings.apply_look(input);
}

}  // namespace skynet::editor::preview_settings
