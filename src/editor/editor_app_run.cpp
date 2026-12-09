// EditorApp's loop: what the command line opens, the frames until the window is
// closed, and the batch runs over every mission.

#include <algorithm>
#include <map>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"
#include "assets/missions/mission_table.h"
#include "editor/edit_document.h"
#include "editor/editor_app.h"
#include "editor/editor_clock.h"
#include "editor/editor_world.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

constexpr float radians = 3.14159265358979323846f / 180.0f;

}  // namespace

// ---- the start --------------------------------------------------------------

bool EditorApp::open_start() {
    const bool opened = options_.arena
                            ? opener_.open_arena(*options_.arena)
                            : (place_keeper_.overridden()
                                   ? opener_.open(options_.mission.value_or(1),
                                                  options_.instance)
                                   : opener_.restore_place());
    if (!opened) {
        return false;
    }

    if (options_.select && !select_and_fly(*options_.select)) {
        return false;
    }

    if (options_.pos) {
        camera_.eye = *options_.pos;
    }
    if (options_.yaw) {
        camera_.yaw = *options_.yaw * radians;
    }
    if (options_.pitch) {
        camera_.pitch = *options_.pitch * radians;
    }
    if (options_.place && !place_.arm(*options_.place)) {
        return false;
    }
    if (options_.move && !move_entity(*options_.move)) {
        return false;
    }
    return !options_.preview || preview_.start(*options_.preview);
}

bool EditorApp::select_and_fly(int key) {
    if (!shown_.instance() || !session_.world()) {
        retroeng::Log::error("Edit", "--select: no level is shown");
        return false;
    }
    if (session_.entity_at(*shown_.instance(), key) == nullptr) {
        retroeng::Log::error(
            "Edit",
            "--select: the shown level has no entity " + std::to_string(key));
        return false;
    }

    const OutlinerItem item{*shown_.instance(), key};
    selection_.select(item);
    opener_.fly_to(item);
    return true;
}

bool EditorApp::move_entity(const MoveEntity& move) {
    const std::optional<std::string> layer = shown_.layer();
    const formats::MapEntity* e =
        layer ? session_.entity_at(shown_.instance().value_or(""), move.key)
              : nullptr;
    if (!layer || e == nullptr) {
        retroeng::Log::error("Edit", "--move: the shown level has no entity " +
                                         std::to_string(move.key));
        return false;
    }

    EditDocument& doc = *session_.doc();
    doc.set_fields(
        *layer, move.key,
        {{"x", e->x + move.x}, {"y", e->y + move.y}, {"z", e->z + move.z}},
        std::nullopt, std::string("Move"));
    doc.end_drag();
    retroeng::Log::info(
        "Edit", "Moved " + *layer + " entity " + std::to_string(move.key) +
                    " by " + std::to_string(move.x) + ", " +
                    std::to_string(move.y) + ", " + std::to_string(move.z));
    return true;
}

// ---- the loop ---------------------------------------------------------------

int EditorApp::run() {
    if (!window_.renderer() || !open_start()) {
        return 1;
    }

    // Ready: the first frame below shows the window (reveal_) and closes the
    // splash.
    last_frame_ns_ = now_ns();
    place_keeper_.loop_started();
    for (int number = 1; number <= options_.frames; ++number) {
        // A close with unsaved edits asks first; a second close goes.
        if (!window_.window()->pump_events(preview_.input() ? *preview_.input()
                                                            : input_) &&
            prompt_.close_window()) {
            break;
        }

        // Folders and files picked in the OS dialogs reach their boxes here,
        // on the main thread.
        window_.dialogs().pump();

        if (prompt_.quitting()) {
            break;
        }

        if (window_.window()->minimised()) {
            window_.window()->wait_events();
            continue;
        }

        const std::int64_t now = now_ns();
        const double dt = capture_.step(std::min(
            static_cast<double>(now - last_frame_ns_) / 1'000'000'000.0, 0.1));
        last_frame_ns_ = now;
        const float seconds = static_cast<float>(dt);
        const bool last = number == options_.frames;
        if (!frame(seconds, last ? options_.screenshot : std::nullopt,
                   last ? options_.window_screenshot : std::nullopt)) {
            return 1;
        }
    }

    capture_.report();
    const bool saved =
        !options_.save_as || save_.save_to(*options_.save_as, true);
    return saved && !layout_.failed() ? 0 : 1;
}

bool EditorApp::frame(float seconds,
                      const std::optional<std::string>& screenshot,
                      const std::optional<std::string>& window_screenshot) {
    capture_.frame();
    script_.frame();
    const float rate = 1.0f / std::max(seconds, 1e-4f);
    fps_ =
        fps_ <= 0.0f ? rate : fps_ * 0.95f + 0.05f / std::max(seconds, 1e-4f);
    play_test_.frame();
    // Before the draws: what changes the level shown changes it here, not in
    // the panels built during the present (a preview asked there included),
    // and before the MCP calls that came after it.
    opener_.show_asked();
    // The MCP calls waiting, before anything is drawn (a call may show
    // another level).
    mcp_.frame();
    if (preview_.running()) {
        if (!preview_.frame(seconds, screenshot)) {
            draw(screenshot, std::nullopt);
        }
        return true;
    }

    if (!view_clicks_.scripted()) {
        return false;
    }

    autosave_.frame();

    camera_.fly(seconds, viewport_, *window_.window());
    if (!terrain_tools_.input(seconds)) {
        transform_.input();
        const ClickUse use = box_select_.input();
        if (viewport_.clicked() && use == ClickUse::Pick) {
            view_clicks_.click();
        }
    }
    viewport_.forget_click();

    if (!transform_.dragging()) {
        opener_.rebuild_when_due();
    }
    draw(screenshot, window_screenshot);
    return true;
}

// ---- the batch runs ---------------------------------------------------------

int EditorApp::check_missions() {
    if (!window_.renderer()) {
        return 1;
    }
    int failed = 0;
    const missions::MissionTable table =
        missions::MissionTable::playable(session_.data()->game());
    for (const missions::Mission& mission : table.missions()) {
        if (!opener_.open(mission.number)) {
            ++failed;
            continue;
        }

        EditorWorld& world = *session_.world();
        for (const retroeng::WorldInstance& instance :
             world.world().instances()) {
            if (!opener_.show(instance.id)) {
                ++failed;
                continue;
            }

            world.properties(OutlinerItem{instance.id, -1});
            int rows = 0;
            for (EntityKind kind : EditorWorld::kinds()) {
                for (const formats::MapEntity& e :
                     world.entities(instance.id, kind)) {
                    rows +=
                        static_cast<int>(world
                                             .properties(OutlinerItem{
                                                 instance.id, e.file_offset})
                                             .size());
                    (void)EditorWorld::label(*world.map(instance.id), e);
                }
            }

            selection_.set_primary(OutlinerItem{instance.id, -1});
            window_.window()->pump_events(input_);
            draw(std::nullopt, std::nullopt);
            retroeng::Log::info(
                "Edit", "Mission " + std::to_string(mission.number) + " " +
                            instance.id + ": drawn, " + std::to_string(rows) +
                            " property rows");
        }
    }
    return failed == 0 ? 0 : 1;
}

int EditorApp::cycle_missions(const std::vector<int>& missions) {
    if (!window_.renderer()) {
        return 1;
    }
    const retroeng::render::Renderer& renderer = *window_.renderer();
    std::map<int, std::pair<int, int>> seen;
    int failed = 0;
    for (int number : missions) {
        if (!opener_.open(number)) {
            ++failed;
            continue;
        }

        for (int i = 0; i < 2; ++i) {
            window_.window()->pump_events(input_);
            draw(std::nullopt, std::nullopt);
        }

        const std::pair<int, int> counts{renderer.texture_count(),
                                         renderer.mesh_count()};
        retroeng::Log::info("Edit",
                            "Mission " + std::to_string(number) + ": " +
                                std::to_string(counts.first) + " textures, " +
                                std::to_string(counts.second) + " meshes");
        const auto before = seen.find(number);
        if (before != seen.end() && before->second != counts) {
            retroeng::Log::error(
                "Edit",
                "Mission " + std::to_string(number) + " opened again holds " +
                    std::to_string(counts.first) + " textures / " +
                    std::to_string(counts.second) + " meshes, " +
                    std::to_string(before->second.first) + " / " +
                    std::to_string(before->second.second) + " the first time");
            ++failed;
        }
        seen[number] = counts;
    }
    return failed == 0 ? 0 : 1;
}

}  // namespace skynet::editor
