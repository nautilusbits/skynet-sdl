#include "editor/prefs_sync.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/editor/imgui_host.h"
#include "editor/editor_window.h"
#include "editor/link_lines.h"
#include "editor/marker_boxes.h"
#include "editor/mission_opener.h"
#include "editor/place_panel.h"
#include "editor/prefs_file.h"
#include "editor/save_slot.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/view_choices.h"

namespace skynet::editor {

PrefsSync::PrefsSync(EditorPrefs& prefs, PrefsFile& prefs_file,
                     ViewChoices& view, SaveSlot& save_slot, ShownLevel& shown,
                     MissionOpener& opener, EditorWindow& window,
                     TransformTool& transform, PlacePanel& place,
                     MarkerBoxes& markers, LinkLines& links)
    : prefs_(prefs),
      prefs_file_(prefs_file),
      view_(view),
      save_slot_(save_slot),
      shown_(shown),
      opener_(opener),
      window_(window),
      transform_(transform),
      place_(place),
      markers_(markers),
      links_(links) {}

void PrefsSync::view_from_prefs() {
    view_.kinds_from(prefs_);
    transform_.set_mode(prefs_.gizmo);
    place_.tab_from_prefs();
}

void PrefsSync::capture() {
    if (view_.keep(prefs_)) {
        prefs_file_.mark();
    }

    if (transform_.mode() != prefs_.gizmo) {
        prefs_.gizmo = transform_.mode();
        prefs_file_.mark();
    }

    if (place_.kind() != prefs_.place_tab) {
        prefs_.place_tab = place_.kind();
        prefs_file_.mark();
    }

    if (save_slot_.keep(prefs_)) {
        prefs_file_.mark();
    }
}

void PrefsSync::reset_settings() {
    use_prefs(prefs_.reset());
    retroeng::Log::info("Edit", "Settings reset");
}

void PrefsSync::register_commands(
    retroeng::commands::CommandRegistry& commands) {
    commands.add(
        "pref", "pref [name [value]]",
        [this](const retroeng::commands::CommandArgs& args) {
            return pref_command(args.optional_word(0), args.rest(1));
        },
        "lists, prints or sets a preference (its name in the preferences "
        "file)");
    commands.add(
        "pref.reset", "pref.reset",
        [this](const retroeng::commands::CommandArgs&) {
            reset_settings();
            return std::string("Settings reset");
        },
        "View > Reset settings");
    commands.add(
        "view_distance", "view_distance [units|0]",
        [this](const retroeng::commands::CommandArgs& args) {
            return view_distance_command(args.optional_word(0));
        },
        "prints or sets how far the viewport draws, world units (0: the "
        "map's own)");
}

void PrefsSync::use_prefs(EditorPrefs next) {
    const bool rebuild = next.show_robots != view_.robots ||
                         next.show_effects != view_.effects ||
                         next.default_look != view_.settings.look;
    const bool sprites = next.show_sprites != view_.sprites;
    next.window = prefs_.window;
    prefs_ = std::move(next);
    view_from_prefs();
    view_.look_from(prefs_);
    save_slot_.use(prefs_);
    if (window_.imgui()) {
        prefs_.follow_system_scale(window_.imgui()->system_scale());
    }
    markers_.invalidate();
    links_.invalidate();
    prefs_file_.mark();
    if (sprites) {
        shown_.apply_sprites();
    }
    if (rebuild) {
        opener_.reload();
        return;
    }
    shown_.apply_look();
}

std::string PrefsSync::pref_command(const std::optional<std::string>& name,
                                    const std::string& value) {
    if (!name) {
        return prefs_.to_json();
    }

    if (value.empty()) {
        const std::optional<std::string> now = prefs_.get(*name);
        if (!now) {
            throw retroeng::commands::CommandUsageException("no preference \"" +
                                                            *name + "\"");
        }
        return *name + " = " + *now;
    }

    std::optional<std::string> error;
    const std::optional<EditorPrefs> next = prefs_.with(*name, value, error);
    if (!next) {
        throw retroeng::commands::CommandUsageException(error.value_or(""));
    }

    use_prefs(*next);
    const std::optional<std::string> now = prefs_.get(*name);
    return *name + " = " + now.value_or(std::string());
}

std::string PrefsSync::view_distance_command(
    const std::optional<std::string>& units) {
    if (units) {
        char* end = nullptr;
        const float far = std::strtof(units->c_str(), &end);
        if (end == units->c_str() || *end != '\0' || !std::isfinite(far)) {
            throw retroeng::commands::CommandUsageException(
                "view_distance takes world units, not \"" + *units + "\"");
        }

        prefs_.draw_distance = EditorPrefs::view_distance(far);
        prefs_file_.mark();
    }

    if (prefs_.draw_distance <= 0.0f) {
        return "view_distance = 0 (the map's own)";
    }

    char text[64];
    std::snprintf(text, sizeof(text), "view_distance = %.0f",
                  static_cast<double>(prefs_.draw_distance));
    return text;
}

}  // namespace skynet::editor
