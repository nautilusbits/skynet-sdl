#include "editor/view_choices.h"

#include "editor/editor_options.h"
#include "editor/editor_prefs.h"

namespace skynet::editor {

void ViewChoices::start(const EditorOptions& options,
                        const EditorPrefs& prefs) {
    settings.look = options.look.value_or(prefs.default_look);
    surfaces = options.surfaces.value_or(Surfaces::Textured);
    prefs.apply_to(settings);
    look_kept_ = settings.look;
}

void ViewChoices::kinds_from(const EditorPrefs& prefs) {
    links = prefs.show_links;
    markers = prefs.show_markers;
    lights = prefs.show_lights;
    sprites = prefs.show_sprites;
    robots = prefs.show_robots;
    effects = prefs.show_effects;
}

void ViewChoices::look_from(const EditorPrefs& prefs) {
    settings.look = prefs.default_look;
    surfaces = Surfaces::Textured;
    look_kept_ = prefs.default_look;
    prefs.apply_to(settings);
}

const char* ViewChoices::look_name() const {
    if (surfaces == Surfaces::Flat) {
        return "FLAT";
    }
    return settings.look == Look::Enhanced ? "ENHANCED" : "ORIGINAL";
}

bool ViewChoices::keep(EditorPrefs& prefs) {
    bool changed = false;
    if (links != prefs.show_links || markers != prefs.show_markers ||
        lights != prefs.show_lights || sprites != prefs.show_sprites ||
        robots != prefs.show_robots || effects != prefs.show_effects) {
        prefs.show_links = links;
        prefs.show_markers = markers;
        prefs.show_lights = lights;
        prefs.show_sprites = sprites;
        prefs.show_robots = robots;
        prefs.show_effects = effects;
        changed = true;
    }

    // View > Look: the look the editor opens in next time.
    if (settings.look != look_kept_) {
        prefs.default_look = settings.look;
        look_kept_ = settings.look;
        changed = true;
    }
    return changed;
}

}  // namespace skynet::editor
