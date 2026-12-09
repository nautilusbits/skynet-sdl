#pragma once

// Port of SkyNet.Edit/SoundEdits.cs (editor-tools plan, T4): a .wav copied into
// the save mod as sounds/NAME.wav (NAME the archive file's stem: EXPLO1.RAW ->
// sounds/EXPLO1.wav), one undo step that puts back the mod's earlier file (or
// none); and the moddable table `sounds` (SoundEventRow) in the Tables grid, a
// sample's playback keyed by its name without extension.
//
//   sample | volume | range | pitch | priority | loop
//   EXPLO1 | 1      | 0     | 1     | 0        | yes   (volume 0-2, pitch
//                                                        0.25-4; range 0: the
//                                                        game's own)
//
// The sound viewer (EditorApp.Sounds.cs) reads a sample's row through the
// Tables window (TableGrid::row) and shows it with TablesWindow::show().

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/audio/sound.h"
#include "retroeng/editor/undo_stack.h"
#include "data/table_rows.h"
#include "editor/table_grid.h"
#include "editor/table_sources.h"

namespace skynet::editor {

/// "Replace in mod..." for a game sample: whether the mounted mods replace it,
/// and copying a WAV in as its replacement (one undo step).
class SampleEdit {
public:
    /// The mod path of `sample`'s replacement: "sounds/EXPLO1.wav"
    /// (SoundMods::path_of()).
    static std::string mod_path(std::string_view sample);

    /// The mounted mods' replacement of `sample` as the game plays it: the
    /// decoded sound, its origin ("mine:sounds/EXPLO1.wav") and its file.
    struct Modded {
        std::shared_ptr<const retroeng::audio::Sound> sound;
        std::string origin;
        std::vector<std::uint8_t> bytes;
    };

    /// Nullopt when the DOS sample plays.
    static std::optional<Modded> modded(std::string_view sample);

    /// Copies `wav` in as `sample`'s replacement on `history`; `changed` runs
    /// after each do and undo (the mod mounted again). Throws
    /// std::runtime_error when `wav` is not a PCM 8/16-bit mono or stereo WAV
    /// the game can decode.
    static std::string replace(retroeng::editor::UndoStack& history,
                               const std::string& mod_folder,
                               const std::string& sample,
                               const std::string& wav,
                               std::function<void()> changed = {});
};

/// The moddable table `sounds`: no shipped rows, the base the mods under the
/// save mod over an empty table; "Edit sound settings" adds a row at
/// SoundEventRow::make_default().
class SoundSettingsSource final : public TableSource {
public:
    static constexpr const char* table_name = "sounds";
    static constexpr const char* sample = "sample";
    static constexpr const char* volume = "volume";
    static constexpr const char* range = "range";
    static constexpr const char* pitch = "pitch";
    static constexpr const char* priority = "priority";
    static constexpr const char* loop = "loop";

    /// The columns, in the grid's order.
    static const std::vector<GridColumn>& fixed_columns();

    /// The column of `key`; -1 when there is none.
    static int column_of(std::string_view key);

    /// A sample's row key: "explo1.raw" -> "EXPLO1".
    static std::string key_of(std::string_view sample);

    /// A new row for `sample`: the one that changes nothing.
    static Row new_row(std::string_view sample);

    /// A grid row as the table's row.
    static data::SoundEventRow row_of(const Row& row);

    // ---- TableSource ----
    const std::string& name() const override;
    std::string path_of(const std::string& folder) const override;
    const std::vector<GridColumn>& columns() const override {
        return fixed_columns();
    }
    bool can_add() const override { return false; }
    bool writable() const override { return true; }
    LoadedTable load(retroeng::VirtualFileSystem* under,
                     const std::optional<std::string>& folder) const override;
    std::vector<std::string> save(const std::string& folder,
                                  const std::vector<Row>& base_rows,
                                  const std::vector<Row>& rows) const override;
    std::optional<Row> new_row(const Row& /*from*/,
                               const std::vector<Row>& /*rows*/) const override {
        return std::nullopt;
    }
};

}  // namespace skynet::editor
