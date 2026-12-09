#pragma once

// The editor's side of the sound viewer and music player (Port of
// SkyNet.Edit/EditorApp.Sounds.cs): sound.replace, sound.uses, sound.settings,
// music.play, music.stop.

#include <optional>
#include <string>
#include <string_view>

#include "data/table_rows.h"
#include "editor/sound_viewer.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class AssetActions;
class EditorAudio;
class EditorSession;
class EditorTables;
class EditorViewers;
class EditorWindow;
class ModMounts;
class SaveSlot;

class SoundViewerHost : public SoundHost {
public:
    SoundViewerHost(EditorSession& session, SaveSlot& save_slot,
                    ModMounts& mods, EditorWindow& window, EditorTables& tables,
                    AssetActions& assets, EditorViewers& viewers,
                    retroeng::commands::CommandRegistry& commands);

    /// sound.* and music.*.
    void register_commands();

    // SoundHost
    EditorAudio& audio() override;
    std::optional<std::string> save_mod() override;
    void replace_sound(std::string_view sample) override;
    std::optional<data::SoundEventRow> settings(
        std::string_view sample) override;
    void edit_settings(std::string_view sample) override;

private:
    /// sound.replace: the .wav into the save mod as one undo step.
    std::string sound_replace(const std::string& sample,
                              const std::string& wav);
    /// A sample replaced or taken back: the mod mounted again, the viewer and
    /// list refreshed.
    void sample_changed();
    /// sound.uses: the DOS ids, then each use as "kind: what".
    static std::string sound_uses(const std::string& sample);
    /// sound.settings: the row added at the sample's DOS values when missing,
    /// then shown.
    std::string sound_settings(const std::string& sample);
    std::string music_play(const std::string& song);
    std::string music_stop();

    EditorSession& session_;
    SaveSlot& save_slot_;
    ModMounts& mods_;
    EditorWindow& window_;
    EditorTables& tables_;
    AssetActions& assets_;
    EditorViewers& viewers_;
    retroeng::commands::CommandRegistry& commands_;
};

}  // namespace skynet::editor
