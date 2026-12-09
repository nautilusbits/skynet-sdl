#include "editor/sound_viewer_host.h"

#include <cctype>
#include <cstddef>
#include <exception>
#include <vector>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "editor/asset_actions.h"
#include "editor/editor_audio.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_viewers.h"
#include "editor/editor_window.h"
#include "editor/mod_mounts.h"
#include "editor/save_slot.h"
#include "editor/sound_edits.h"
#include "editor/sound_usage.h"
#include "editor/sound_viewer.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"

namespace skynet::editor {

namespace {

std::string upper_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string join_ints(const std::vector<int>& values) {
    std::string line;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            line += ", ";
        }
        line += std::to_string(values[i]);
    }
    return line;
}

}  // namespace

SoundViewerHost::SoundViewerHost(EditorSession& session, SaveSlot& save_slot,
                                 ModMounts& mods, EditorWindow& window,
                                 EditorTables& tables, AssetActions& assets,
                                 EditorViewers& viewers,
                                 retroeng::commands::CommandRegistry& commands)
    : session_(session),
      save_slot_(save_slot),
      mods_(mods),
      window_(window),
      tables_(tables),
      assets_(assets),
      viewers_(viewers),
      commands_(commands) {}

std::string SoundViewerHost::sound_replace(const std::string& sample,
                                           const std::string& wav) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    try {
        return SampleEdit::replace(session_.history(), *folder, sample, wav,
                                   [this] { sample_changed(); }) +
               "; Edit > Undo takes it back";
    } catch (const std::exception& error) {
        return sample + ": not replaced (" + error.what() + ")";
    }
}

void SoundViewerHost::sample_changed() {
    mods_.mount_save_mod();
    if (viewers_.made_sound_viewer()) {
        viewers_.made_sound_viewer()->refresh();
    }
    assets_.refresh();
}

std::string SoundViewerHost::sound_uses(const std::string& sample) {
    const std::vector<int> ids = SoundUsage::ids(sample);
    const std::vector<SoundUse> uses = SoundUsage::uses(sample);
    std::string lines = sample + ": ids [" + join_ints(ids) + "], " +
                        std::to_string(uses.size()) + " uses";
    for (const SoundUse& use : uses) {
        lines += "\n  " + use.kind + ": " + use.what;
    }
    return lines;
}

std::string SoundViewerHost::sound_settings(const std::string& sample) {
    if (!tables_.window()) {
        return std::string(SoundSettingsSource::table_name) +
               " does not read (see the log)";
    }
    TableGrid* grid = tables_.window()->grid(SoundSettingsSource::table_name);
    if (grid == nullptr) {
        return std::string(SoundSettingsSource::table_name) +
               " does not read (see the log)";
    }

    const std::string key = SoundSettingsSource::key_of(sample);
    const std::string said =
        grid->row(key) == nullptr
            ? grid->put(session_.history(), SoundSettingsSource::new_row(key))
            : std::string(SoundSettingsSource::table_name) + " " + key;
    tables_.window()->show(SoundSettingsSource::table_name, key);
    return said;
}

std::string SoundViewerHost::music_play(const std::string& song) {
    EditorAudio& sound = audio();
    if (sound.song(song) == nullptr) {
        return song + ": not a song in the data";
    }

    sound.play_song(song);
    return upper_ascii(song) + " playing" +
           (sound.audible() ? "" : " (no audio device)");
}

std::string SoundViewerHost::music_stop() {
    if (viewers_.made_audio()) {
        viewers_.made_audio()->stop_song();
    }
    return "Music stopped";
}

std::optional<std::string> SoundViewerHost::save_mod() {
    if (!save_slot_.folder()) {
        return std::nullopt;
    }
    return save_slot_.name();
}

void SoundViewerHost::replace_sound(std::string_view sample) {
    const std::string name(sample);
    window_.dialogs().open_file(
        window_.window(), std::nullopt,
        [this, name](std::optional<std::string> picked) {
            if (picked) {
                assets_.run_command("sound.replace " + name + " \"" + *picked +
                                    "\"");
            }
        },
        std::optional<std::string>("Replace sound " + name + " with a .wav"));
}

std::optional<data::SoundEventRow> SoundViewerHost::settings(
    std::string_view sample) {
    if (!tables_.window()) {
        return std::nullopt;
    }
    TableGrid* grid = tables_.window()->grid(SoundSettingsSource::table_name);
    if (grid == nullptr) {
        return std::nullopt;
    }
    const Row* row = grid->row(SoundSettingsSource::key_of(sample));
    if (row == nullptr) {
        return std::nullopt;
    }
    return SoundSettingsSource::row_of(*row);
}

void SoundViewerHost::edit_settings(std::string_view sample) {
    assets_.run_command("sound.settings " + std::string(sample));
}

void SoundViewerHost::register_commands() {
    commands_.add(
        "sound.replace", "sound.replace <sample> <file.wav>",
        [this](const retroeng::commands::CommandArgs& args) {
            return sound_replace(args.word(0), args.word(1));
        },
        "copies the .wav into the save mod as sounds/NAME.wav (the sample the "
        "game plays); Edit > Undo takes it back");
    commands_.add(
        "sound.uses", "sound.uses <sample>",
        [](const retroeng::commands::CommandArgs& args) {
            return sound_uses(args.word(0));
        },
        "the DOS ids naming the sample and the weapons, ammo, robots, acts and "
        "game code playing it");
    commands_.add(
        "sound.settings", "sound.settings <sample>",
        [this](const retroeng::commands::CommandArgs& args) {
            return sound_settings(args.word(0));
        },
        "adds (when missing) and shows the sample's row of the sounds table "
        "(Tables > Save writes it)");
    commands_.add(
        "music.play", "music.play <song>",
        [this](const retroeng::commands::CommandArgs& args) {
            return music_play(args.word(0));
        },
        "plays an HMI song (T200.HMI, TITLE.HMI) looping");
    commands_.add(
        "music.stop", "music.stop",
        [this](const retroeng::commands::CommandArgs&) { return music_stop(); },
        "stops the song");
}

EditorAudio& SoundViewerHost::audio() {
    return viewers_.audio();
}

}  // namespace skynet::editor
