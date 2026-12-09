#include "editor/new_map_windows.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <exception>

#include <imgui.h>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/content_root.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "assets/missions/mission_file.h"
#include "audio/music_tracks.h"
#include "editor/editor_session.h"
#include "editor/help_tips.h"
#include "editor/mission_browser.h"
#include "editor/mission_edits.h"
#include "editor/mission_opener.h"
#include "editor/mod_mounts.h"
#include "editor/save_as_window.h"
#include "editor/save_slot.h"
#include "editor/unsaved_prompt.h"
#include "formats/game_data.h"
#include "formats/wld_file.h"
#include "formats/wld_terrain.h"
#include "world/baking/block_store.h"

namespace skynet::editor {

namespace {

constexpr int max_mission_maps = 8;
const char* const settings_names[] = {"outdoor", "interior"};
const char* const starts_names[] = {"flat", "generated"};

bool same_name(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

std::string join_paths(const std::vector<std::string>& paths) {
    std::string line;
    for (const std::string& path : paths) {
        if (!line.empty()) {
            line += ", ";
        }
        line += path;
    }
    return line;
}

std::string map_label(int number) {
    char text[24];
    std::snprintf(text, sizeof text, "MAP.%03d", number);
    return text;
}

std::string game_label(formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? "FutureShock" : "SkyNet";
}

bool interior_word(const std::optional<std::string>& word) {
    return word && *word == settings_names[1];
}

}  // namespace

NewMapWindows::NewMapWindows(EditorSession& session, SaveSlot& save_slot,
                             SaveAsWindow& save_as, ModMounts& mods,
                             MissionOpener& opener, UnsavedPrompt& prompt,
                             MissionBrowser& missions)
    : session_(session),
      save_slot_(save_slot),
      save_as_(save_as),
      mods_(mods),
      opener_(opener),
      prompt_(prompt),
      missions_(missions) {}

void NewMapWindows::ask_map() {
    new_map_.number = NewMaps::first_free(taken_maps());
    new_error_.reset();
    show_new_map_ = true;
}

void NewMapWindows::ask_mission() {
    new_mission_ = NewMissions::first_free(taken_missions());
    std::snprintf(new_objective_buf_, sizeof new_objective_buf_, "%s",
                  new_objective_.c_str());
    new_error_.reset();
    show_new_mission_ = true;
}

void NewMapWindows::draw_map() {
    if (!show_new_map_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("New Map", &show_new_map_)) {
        ImGui::InputInt("MAP number", &new_map_.number);
        map_form(new_map_, MapFormRows::OneMap);
        new_target();
        if (ImGui::Button("Create")) {
            new_error_ = create_map(new_map_);
            show_new_map_ = new_error_.has_value();
        }
    }

    ImGui::End();
}

void NewMapWindows::draw_mission() {
    if (!show_new_mission_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("New Mission", &show_new_mission_)) {
        ImGui::InputInt("Mission number", &new_mission_);
        if (ImGui::InputText("Objective", new_objective_buf_,
                             sizeof new_objective_buf_)) {
            new_objective_ = new_objective_buf_;
        }
        ImGui::SeparatorText(
            "Maps, in play order (each ends in a doorway to the next; the "
            "last in the objective)");
        const int first = NewMaps::first_free(taken_maps());
        for (int i = 0; i < static_cast<int>(new_mission_maps_.size()); ++i) {
            ImGui::PushID(i);
            int setting = static_cast<int>(
                new_mission_maps_[static_cast<std::size_t>(i)]);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
            char label[32];
            std::snprintf(label, sizeof label, "MAP.%03d", first + i);
            if (ImGui::Combo(label, &setting, settings_names,
                             static_cast<int>(sizeof(settings_names) /
                                              sizeof(settings_names[0])))) {
                new_mission_maps_[static_cast<std::size_t>(i)] =
                    static_cast<formats::MapSetting>(setting);
            }

            ImGui::SameLine();
            if (new_mission_maps_.size() > 1 && ImGui::SmallButton("Remove")) {
                new_mission_maps_.erase(new_mission_maps_.begin() + i);
            }

            ImGui::PopID();
        }

        if (static_cast<int>(new_mission_maps_.size()) < max_mission_maps &&
            ImGui::SmallButton("Add map")) {
            new_mission_maps_.push_back(formats::MapSetting::Outdoor);
        }

        ImGui::SeparatorText("Every map");
        map_form(new_map_, MapFormRows::EveryMap);
        new_target();
        if (ImGui::Button("Create")) {
            new_error_ =
                create_mission(new_mission_, new_mission_maps_, new_objective_);
            show_new_mission_ = new_error_.has_value();
        }
    }

    ImGui::End();
}

void NewMapWindows::register_commands(
    retroeng::commands::CommandRegistry& commands) {
    commands.add(
        "map.new", "map.new [number] [outdoor|interior] [flat|generated]",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            const std::set<int> taken = taken_maps();
            NewMapSpec spec = new_map_;
            spec.number =
                args.optional_int(0).value_or(NewMaps::first_free(taken));
            spec.setting = interior_word(args.optional_word(1))
                               ? formats::MapSetting::Interior
                               : formats::MapSetting::Outdoor;
            spec.terrain = args.optional_word(2) == starts_names[1]
                               ? TerrainStart::Generated
                               : TerrainStart::Flat;
            const std::optional<std::string> error = create_map(spec);
            return error ? *error : map_label(spec.number) + " made";
        },
        "File > New Map: a new map in the save mod, added to the open mission");
    commands.add(
        "mission.new", "mission.new [number] [outdoor|interior ...]",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            const int count = std::max(args.count() - 1, 1);
            std::vector<formats::MapSetting> settings;
            settings.reserve(static_cast<std::size_t>(count));
            for (int i = 1; i <= count; ++i) {
                settings.push_back(interior_word(args.optional_word(i))
                                       ? formats::MapSetting::Interior
                                       : formats::MapSetting::Outdoor);
            }
            const int number = args.optional_int(0).value_or(
                NewMissions::first_free(taken_missions()));
            const std::optional<std::string> error =
                create_mission(number, settings, new_objective_);
            return error ? *error
                         : "Mission " + std::to_string(number) + " made";
        },
        "File > New Mission: a new mission of new maps in the save mod, "
        "opened");
}

std::optional<std::string> NewMapWindows::create_map(NewMapSpec spec,
                                                     ShowAt show) {
    const std::optional<std::string> folder = save_folder_or_ask();
    if (!folder) {
        return "No save mod: choose one (File > Save As Mod)";
    }

    if (session_.data() == nullptr) {
        return "No data set";
    }

    const std::set<int> taken = taken_maps();
    if (const std::optional<std::string> refused =
            NewMaps::refuse(spec, *session_.data(), taken)) {
        return refused;
    }

    try {
        const NewMapFiles files = NewMaps::build(*session_.data(), spec);
        const std::vector<std::string> written = NewMaps::write(*folder, files);
        retroeng::Log::info("Edit", "New map: " + join_paths(written) + " in " +
                                        save_slot_.name().value_or(""));
    } catch (const std::exception& e) {
        return e.what();
    }

    mounted();
    if (session_.world() && !session_.arena_open()) {
        const std::string id = missions::MissionFile::default_id(spec.number);
        const int number = spec.number;
        session_.edit_mission(
            "New map " + map_label(spec.number),
            [id, number](const missions::MissionFile& mission) {
                return MissionEdits::add_instance(mission, id, number);
            });
        if (show == ShowAt::now) {
            opener_.show(id);
        } else {
            opener_.show_next(id);
        }
    }

    return std::nullopt;
}

std::optional<std::string> NewMapWindows::create_mission(
    int number, const std::vector<formats::MapSetting>& settings,
    const std::string& objective) {
    const std::optional<std::string> folder = save_folder_or_ask();
    if (!folder) {
        return "No save mod: choose one (File > Save As Mod)";
    }

    if (session_.data() == nullptr) {
        return "No data set";
    }

    const std::set<int> maps = taken_maps();
    std::vector<int> free;
    for (int n = mods::ModMaps::first_new; n <= mods::ModMaps::last_new; ++n) {
        if (maps.count(n) == 0) {
            free.push_back(n);
        }
        if (free.size() >= settings.size()) {
            break;
        }
    }
    if (free.size() < settings.size()) {
        return std::to_string(settings.size()) + " maps: the range " +
               std::to_string(mods::ModMaps::first_new) + "-" +
               std::to_string(mods::ModMaps::last_new) + " has " +
               std::to_string(free.size()) + " free";
    }

    NewMissionSpec spec;
    spec.number = number;
    spec.maps.reserve(settings.size());
    for (std::size_t i = 0; i < settings.size(); ++i) {
        NewMapSpec map = new_map_;
        map.number = free[i];
        map.setting = settings[i];
        spec.maps.push_back(map);
    }
    spec.objective = objective;
    if (const std::optional<std::string> refused = NewMissions::refuse(
            spec, *session_.data(), taken_missions(), maps)) {
        return refused;
    }

    try {
        const std::vector<std::string> written =
            NewMissions::write(*session_.data(), *folder, spec);
        retroeng::Log::info("Edit", "New mission " + std::to_string(number) +
                                        ": " + join_paths(written) + " in " +
                                        save_slot_.name().value_or(""));
    } catch (const std::exception& e) {
        return e.what();
    }

    mounted();
    prompt_.request_open(OpenTarget{session_.data()->game(), number, false});
    return std::nullopt;
}

std::set<int> NewMapWindows::taken_maps() {
    const std::unique_ptr<retroeng::VirtualFileSystem> mods = all_mods();
    return NewMaps::taken(*session_.data(), mods.get());
}

std::set<int> NewMapWindows::taken_missions() {
    const std::unique_ptr<retroeng::VirtualFileSystem> mods = all_mods();
    return NewMissions::taken(session_.data()->game(), mods.get());
}

void NewMapWindows::map_form(NewMapSpec& spec, MapFormRows rows) {
    const bool setting = rows == MapFormRows::OneMap;
    int value = static_cast<int>(spec.setting);
    if (setting && ImGui::Combo("Setting", &value, settings_names,
                                static_cast<int>(sizeof(settings_names) /
                                                 sizeof(settings_names[0])))) {
        spec.setting = static_cast<formats::MapSetting>(value);
    }
    if (setting) {
        help_tips::item(HelpPanel::NewMap, "Setting");
    }

    int size = spec.size;
    int terrain = static_cast<int>(spec.terrain);
    int height = spec.height;
    int tile = spec.tile;
    int map_type = spec.map_type;
    int room = spec.room;
    int seed = spec.seed;
    if (!setting || spec.setting == formats::MapSetting::Outdoor) {
        ImGui::InputInt("Size (corners a side)", &size,
                        formats::WldFile::chunk_cells);
        help_tips::item(HelpPanel::NewMap, "Size (corners a side)");
        ImGui::Combo(
            "Ground", &terrain, starts_names,
            static_cast<int>(sizeof(starts_names) / sizeof(starts_names[0])));
        ImGui::SliderInt(
            help_texts::label(HelpPanel::NewMap, "Height (curve index)"),
            &height, 0,
            static_cast<int>(formats::WldTerrain::height_curve().size()) - 1);
        help_tips::item(HelpPanel::NewMap, "Height (curve index)");
        ImGui::SliderInt(
            help_texts::label(HelpPanel::NewMap, "Ground tile (TEXTURE.302)"),
            &tile, 0, NewMaps::tile_count - 1);
        help_tips::item(HelpPanel::NewMap, "Ground tile (TEXTURE.302)");
        if (terrain == static_cast<int>(TerrainStart::Generated)) {
            ImGui::InputInt("Seed", &seed);
        }
    }

    if (!setting || spec.setting == formats::MapSetting::Interior) {
        if (room == 0 && session_.data() != nullptr) {
            room = NewMaps::default_room(session_.data()->game());
        }

        ImGui::InputInt("Interior walls from MAP", &room);
        help_tips::item(HelpPanel::NewMap, "Interior walls from MAP");
    }

    ImGui::SliderInt(
        help_texts::label(HelpPanel::NewMap, "Maptype (song)"), &map_type, 0,
        static_cast<int>(audio::MusicTracks::by_map_type().size()) - 1);
    help_tips::item(HelpPanel::NewMap, "Maptype (song)");
    ImGui::TextDisabled(
        "%s", std::string(audio::MusicTracks::for_map_type(map_type)).c_str());
    spec.size = size;
    spec.terrain = static_cast<TerrainStart>(terrain);
    spec.height = height;
    spec.tile = tile;
    spec.map_type = map_type;
    spec.room = room;
    spec.seed = seed;
}

void NewMapWindows::new_target() {
    if (save_slot_.name()) {
        const std::string line = "Written to the mod " + *save_slot_.name() +
                                 " (" + game_label(session_.data()->game()) +
                                 ")";
        ImGui::TextWrapped("%s", line.c_str());
    } else {
        ImGui::TextWrapped(
            "No save mod: Create asks for one (File > Save As Mod).");
    }

    if (new_error_) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s",
                           new_error_->c_str());
    }
}

std::optional<std::string> NewMapWindows::save_folder_or_ask() {
    if (const std::optional<std::string> folder = save_slot_.folder()) {
        return folder;
    }

    save_as_.ask();
    return std::nullopt;
}

void NewMapWindows::mounted() {
    mods_.mount_save_mod();
    if (session_.blocks()) {
        session_.blocks()->mount();
    }
    missions_.forget_names();
}

std::unique_ptr<retroeng::VirtualFileSystem> NewMapWindows::all_mods() {
    retroeng::ContentRoot root(save_slot_.mods_dir());
    std::vector<std::string> names;
    for (const retroeng::ModSource& mod : root.discover()) {
        bool system = false;
        for (const std::string& name : save_slot_.system_mods()) {
            if (same_name(name, mod.name)) {
                system = true;
                break;
            }
        }
        if (!system) {
            names.push_back(mod.name);
        }
    }

    return root.mount({}, names);
}

}  // namespace skynet::editor
