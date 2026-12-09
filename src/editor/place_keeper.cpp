#include "editor/place_keeper.h"

#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/prefs_file.h"
#include "editor/shown_level.h"

namespace skynet::editor {

PlaceKeeper::PlaceKeeper(const EditorOptions& options, EditorSession& session,
                         const ShownLevel& shown, const EditorCamera& camera,
                         PrefsFile& prefs_file)
    : options_(options),
      session_(session),
      shown_(shown),
      camera_(camera),
      prefs_file_(prefs_file),
      // The command line's mission, camera or instance is not the file's place.
      kept_(!overridden()) {}

bool PlaceKeeper::overridden() const {
    return options_.mission || options_.arena || options_.instance ||
           options_.game || options_.pos || options_.yaw || options_.pitch;
}

const std::optional<EditorPlace>& PlaceKeeper::kept() const {
    return prefs_file_.prefs().place;
}

void PlaceKeeper::level_shown() {
    kept_ = kept_ || looping_;
    capture();
}

void PlaceKeeper::capture() {
    if (!kept_ || !shown_.instance() || !session_.world()) {
        return;
    }
    const OpenTarget target = session_.current();
    EditorPlace place;
    place.game = target.game;
    place.number = target.number;
    place.arena = target.arena;
    place.instance = shown_.instance();
    place.eye = camera_.eye;
    place.yaw = camera_.yaw;
    place.pitch = camera_.pitch;
    const std::optional<EditorPlace>& old = prefs_file_.prefs().place;
    const bool same =
        old && old->game == place.game && old->number == place.number &&
        old->arena == place.arena && old->instance == place.instance &&
        old->eye == place.eye && old->yaw == place.yaw &&
        old->pitch == place.pitch;
    if (!same) {
        prefs_file_.prefs().place = place;
        prefs_file_.mark();
    }
}

}  // namespace skynet::editor
