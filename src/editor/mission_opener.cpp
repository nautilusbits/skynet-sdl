#include "editor/mission_opener.h"

#include <cstdio>
#include <utility>

#include "retroeng/core/log.h"
#include "assets/missions/mission_file.h"
#include "editor/editor_camera.h"
#include "editor/editor_clock.h"
#include "editor/editor_prefs.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/place_keeper.h"
#include "editor/prefs_file.h"
#include "editor/save_slot.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/splash_screen.h"
#include "editor/window_reveal.h"
#include "gameplay/player/player_start.h"
#include "render/level.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

using retroeng::Vec3;

}  // namespace

MissionOpener::MissionOpener(EditorSession& session, ShownLevel& shown,
                             EditorCamera& camera, Selection& selection,
                             PrefsFile& prefs_file, const SaveSlot& save_slot,
                             EditorWindow& window, WindowReveal& reveal,
                             PlaceKeeper& place)
    : session_(session),
      shown_(shown),
      camera_(camera),
      selection_(selection),
      prefs_file_(prefs_file),
      save_slot_(save_slot),
      window_(window),
      reveal_(reveal),
      place_(place) {}

bool MissionOpener::use_game(formats::GameKind game) {
    if (session_.data()->game() == game) {
        return true;
    }

    if (!session_.can_switch(game)) {
        retroeng::Log::error(
            "Edit",
            missions::MissionFile::game_name(game) +
                ": no data (Future Shock's lives beside SkyNET's, as the "
                "installer puts it)");
        return false;
    }

    shown_.unload();
    document_closed();
    session_.close();
    selection_.clear();
    data_released();
    shown_.mark();
    session_.switch_data(save_slot_.mods_dir());
    retroeng::Log::info("Edit", "Data: " + missions::MissionFile::game_name(
                                               session_.data()->game()));
    return true;
}

bool MissionOpener::open_document(std::shared_ptr<missions::MissionFile> file,
                                  std::optional<std::string> instance) {
    if (!file || !window_.renderer()) {
        return false;
    }
    session_.open(file);
    if (session_.data()->game() == formats::GameKind::SkyNet) {
        prefs_file_.prefs().opened(file->number());
    }
    prefs_file_.save();

    const retroeng::WorldDefinition& world = file->world();
    std::string first = world.start().instance;
    if (instance && world.instance(*instance) != nullptr) {
        first = *instance;
    }
    selection_.set_primary(OutlinerItem{first, -1});
    retroeng::Log::info(
        "Edit", "Mission " + std::to_string(file->number()) + ": " +
                    std::to_string(world.instances().size()) + " instances, " +
                    std::to_string(world.links().size()) + " links, start " +
                    world.start().instance);
    const int arrival =
        world.start().instance == first ? world.start().arrival : 0;
    return show(first, arrival);
}

bool MissionOpener::open(int number, std::optional<std::string> instance) {
    reveal_.step(SplashScreen::mission(number, session_.data()->game()));

    std::shared_ptr<missions::MissionFile> file = session_.load_mission(number);
    if (!file) {
        return false;
    }
    return open_document(std::move(file), std::move(instance));
}

bool MissionOpener::open_arena(int map) {
    if (!use_game(formats::GameKind::SkyNet)) {
        return false;
    }

    reveal_.step(SplashScreen::arena(map));
    const std::string name = missions::MissionFile::map_name(map);
    if (!session_.data()->load_map(map)) {
        retroeng::Log::error("Edit", "Arena " + name + " is not in the data");
        return false;
    }

    const std::shared_ptr<missions::MissionFile> file =
        session_.open_arena(map);
    const std::string first = file->world().start().instance;
    selection_.set_primary(OutlinerItem{first, -1});
    retroeng::Log::info("Edit", "Arena " + name);
    return show(first);
}

void MissionOpener::open_target(const OpenTarget& target) {
    if (later([this, target] { open_target(target); })) {
        return;
    }

    if (target.game != session_.data()->game()) {
        if (!use_game(target.game)) {
            return;
        }
    }
    if (target.arena) {
        open_arena(target.number);
    } else {
        open(target.number);
    }
}

void MissionOpener::show_asked() {
    // Taken first: a change run here may ask again (it runs now).
    const std::vector<std::function<void()>> asked = std::move(asked_);
    asked_.clear();
    for (const std::function<void()>& change : asked) {
        change();
    }

    if (!show_next_) {
        return;
    }
    const std::string instance = *show_next_;
    show_next_.reset();
    show(instance);
}

bool MissionOpener::show(const std::string& instance, int arrival,
                         bool keep_camera) {
    if (later([this, instance, arrival, keep_camera] {
            show(instance, arrival, keep_camera);
        })) {
        return true;
    }
    if (!session_.world() || !window_.renderer() || !session_.data()) {
        return false;
    }
    const retroeng::WorldInstance* info =
        session_.world()->world().instance(instance);
    if (info == nullptr) {
        return false;
    }

    const std::int64_t started = now_ns();
    shown_.unload();
    shown_.mark();
    if (!shown_.load(*info)) {
        return false;
    }
    level_shown();

    const Level& level = *shown_.level();
    const PlayerStartPosition start =
        PlayerStart::find(level.map(), level.wld(), arrival);
    camera_.start = EditorCamera::Place{start.feet + Vec3{0.0f, 250.0f, 0.0f},
                                        start.yaw, -0.25f};
    if (!keep_camera) {
        camera_.to_start();
        place_.level_shown();
    }

    shown_.apply_sprites();
    const double ms = static_cast<double>(now_ns() - started) / 1'000'000.0;
    char line[256];
    std::snprintf(line, sizeof(line),
                  "%s: MAP.%03d (%s, %zu entities) in %.0f ms",
                  info->id.c_str(), EditorWorld::map_of(*info),
                  level.outdoor() ? "outdoor" : "indoor",
                  level.map().entities().size(), ms);
    retroeng::Log::info("Edit", line);
    return true;
}

void MissionOpener::reload() {
    if (shown_.instance()) {
        // A copy: show() resets the instance, then logs the id on a failed
        // load (C# passes the string by reference to an immutable object).
        const std::string instance = *shown_.instance();
        show(instance, 0, true);
    }
}

void MissionOpener::rebuild_when_due() {
    if (rebuild_due_ == 0 || now_ns() < rebuild_due_) {
        return;
    }
    rebuild_due_ = 0;
    reload();
}

void MissionOpener::fly_to(const OutlinerItem& item) {
    // Whole: the show it may need puts the camera at the start.
    if (later([this, item] { fly_to(item); })) {
        return;
    }
    if (!session_.world() || item.is_instance()) {
        return;
    }
    const formats::MapFile* map = session_.world()->map(item.instance);
    const formats::MapEntity* e =
        map != nullptr ? map->try_get_entity_at(item.entity) : nullptr;
    if (e == nullptr) {
        return;
    }
    if (item.instance != shown_.instance() && !show(item.instance)) {
        return;
    }

    camera_.fly_to(behaviour::BehaviourModel::position(*e));
}

bool MissionOpener::later(std::function<void()> change) {
    if (changes_ == LevelChanges::Now) {
        return false;
    }
    asked_.push_back(std::move(change));
    return true;
}

bool MissionOpener::restore_place() {
    place_.keep();
    const std::optional<EditorPlace> kept = place_.kept();
    if (!kept) {
        return open(1);
    }

    // Not kept while it opens: the start camera would replace the kept one.
    place_.ignore();
    const bool opened = use_game(kept->game) &&
                        (kept->arena ? open_arena(kept->number)
                                     : open(kept->number, kept->instance));
    if (!opened) {
        place_.keep();
        retroeng::Log::warn(
            "Edit",
            std::string("The last ") + (kept->arena ? "arena" : "mission") +
                " (" + missions::MissionFile::game_name(kept->game) + " " +
                std::to_string(kept->number) + ") does not open: mission 1");
        return use_game(formats::GameKind::SkyNet) && open(1);
    }

    if (kept->eye && kept->instance && shown_.instance() &&
        *kept->instance == *shown_.instance()) {
        camera_.eye = *kept->eye;
        camera_.yaw = kept->yaw;
        camera_.pitch = kept->pitch;
    }
    place_.keep();
    return true;
}

}  // namespace skynet::editor
