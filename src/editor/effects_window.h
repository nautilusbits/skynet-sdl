#pragma once

// Port of SkyNet.Edit/EffectsWindow.cs (and its IEffectStage): View > Effect
// editor, the ENHANCED effects (fire, smoke, explosions, sparks, ...) as the
// effects table's rows. The selected one loops in the window's 3D area (the
// stage's own view target: EffectStage); its fields are a property grid. Edits
// are cells of the Tables window's grid: Edit > Undo steps, shown at once,
// amber where they differ from the base, Save writes the changed rows into the
// save mod.
//
//   + 3D preview (drag: turn, wheel: zoom) ---------------------+
//   |                                                           |
//   + effects --+ [Pause] [Trigger] [Save] [Reset to default] --+
//   | fire    * | size     | 1.5   | Reset                      |
//   | smoke     | speed    | 1     | Reset                      |
//   +-----------+---------+-------+----------------------------+

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "editor/play_key.h"
#include "editor/table_grid.h"

namespace retroeng::commands {
class CommandRegistry;
}

namespace retroeng::editor {
class UndoStack;
}

namespace skynet::editor {

class EffectStage;

class EffectsWindow final : public Playback {
public:
    /// The window's title, and the id that keeps its place across a rename.
    static constexpr const char* title = "Effects";
    static constexpr const char* window_id = "###Effects";

    /// `grid` the tables' effects grid (null: the table does not read),
    /// `history` the editor's undo stack.
    EffectsWindow(std::function<TableGrid*()> grid,
                  std::function<retroeng::editor::UndoStack&()> history);

    bool playing() const override { return playing_; }

    void toggle_play() override { playing_ = !playing_; }

    /// The stage the preview runs on (null: no preview, the fields only).
    EffectStage* stage = nullptr;

    /// The fields effect `key` reads (others are shown greyed); empty: all.
    std::function<std::vector<std::string>(const std::string&)> reads;

    /// Raised after a save wrote files (the app mounts the mod again).
    std::function<void()> saved;

    /// Raised when a command shows an effect (the app opens the window).
    std::function<void()> shown;

    /// The effect selected (its key); the first row's when none was picked.
    std::optional<std::string> selected() const;

    /// Selects effect `key`; false when there is none.
    bool select(const std::string& key);

    /// Sets field `field` of the selected effect as one undo step.
    std::string set(const std::string& field, const CellValue& value);

    /// Puts field `field` of the selected effect back to its base value.
    std::string reset(const std::string& field);

    /// Puts the selected effect back to its base.
    std::string reset_row();

    /// Writes the changed effects into the save mod.
    std::string save();

    /// Hands the selected row to the stage and runs it `seconds` on (the
    /// preview's frame step).
    void step(float seconds);

    /// Adds the effect.* commands to `registry`.
    void register_commands(retroeng::commands::CommandRegistry& registry);

    /// Draws the window; `open` false when closed.
    void draw(bool& open);

private:
    /// Whether the shown effect reads a field (one it does not is greyed:
    /// changing it changes nothing).
    enum class FieldUse { Read, Unread };

    /// The picked row; the first when none was picked or it went.
    const Row* selected_row(TableGrid& grid) const;

    /// The table's effect keys, in its order.
    std::vector<std::string> keys() const;

    std::string trigger();

    // ---- the window ----
    void list(TableGrid* table);
    void preview();
    void fields(TableGrid* table);
    void toolbar(TableGrid* table, const Row* row);
    void field(TableGrid& table, const Row& row, const std::string& key,
               int column, FieldUse use);
    void edit(TableGrid& table, const GridColumn& column,
              const std::string& key, int index, const CellValue& value);
    static int column_of(TableGrid& table, const std::string& field);

    std::function<TableGrid*()> grid_;
    std::function<retroeng::editor::UndoStack&()> history_;
    std::optional<std::string> selected_;
    bool playing_ = true;
    double last_time_ = -1.0;
};

}  // namespace skynet::editor
