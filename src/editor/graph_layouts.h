#pragma once

// Port of SkyNet.Edit/GraphLayouts.cs: the trigger graphs' node positions per
// layer, an editor-only file of the save mod, editor/<layer>.graph.json (the
// game does not read it), written with the layers.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/undo_stack.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::editor {

class TriggerGraph;

/// Which layouts a save writes: the changed ones, or every non-empty one (a
/// save into another mod).
enum class LayoutSave { Changed, NonEmpty };

/// The trigger graphs' node positions per layer. A node with no position
/// stands where auto_layout() puts it. Moves and resets are undo steps of the
/// document; a drag's moves merge into one until EditDocument::end_drag().
class GraphLayouts {
public:
    static constexpr const char* format_name = "skynet-graph-layout";
    static constexpr int version = 1;

    /// Auto layout: a column per chain step; in a column, nodes stacked by
    /// their height plus a gap (canvas units).
    static constexpr float column_width = 280.0f;
    static constexpr float row_gap = 24.0f;

    explicit GraphLayouts(retroeng::editor::UndoStack& history);

    /// Raised with the layer's name when its positions change (a move, a
    /// reset, an undo).
    std::function<void(const std::string&)> changed;

    /// The file's path in a mod.
    static std::string path_of(const std::string& layer);

    /// The positions stored for `layer` (empty: all automatic).
    const std::map<int, retroeng::Vec2>& stored(const std::string& layer);

    /// Every node of `graph` placed: its stored position, else the automatic
    /// one.
    std::map<int, retroeng::Vec2> resolve(const TriggerGraph& graph);

    /// Moves nodes to new positions, one undo step (merged while a drag goes
    /// on).
    void move(const std::string& layer,
              const std::map<int, retroeng::Vec2>& moves);

    /// Places nodes now, outside the history: the done edit, for the step that
    /// added them (EditDocument::group_with).
    std::unique_ptr<retroeng::editor::UndoCommand> place(
        const std::string& layer, const std::map<int, retroeng::Vec2>& moves);

    /// Forgets `layer`'s positions (auto layout again), one undo step.
    void reset(const std::string& layer);

    /// The automatic layout, layered left to right by chain order: a node's
    /// column is one past the furthest node leading into it (a loop's back
    /// link ignored), so a chain reads as a row; each connected group of nodes
    /// is a band under the last.
    static std::map<int, retroeng::Vec2> auto_layout(const TriggerGraph& graph);

    /// Reads `layer`'s file from the mods (none, or one that does not read:
    /// empty, logged).
    void load(const retroeng::VirtualFileSystem* vfs,
              const std::string& layer);

    /// Writes the layouts into mod folder `mod_folder`; the paths written.
    std::vector<std::string> save(const std::string& mod_folder,
                                  LayoutSave which);

    /// The layouts were written as they are now.
    void mark_saved();

private:
    using Positions = std::map<int, retroeng::Vec2>;

    struct Entry {
        std::shared_ptr<const Positions> now;
        std::shared_ptr<const Positions> saved;
    };

    Entry& get(const std::string& layer);
    void put(const std::string& layer, std::shared_ptr<const Positions> value);

    static Positions parse(const std::vector<std::uint8_t>& bytes);
    static std::vector<std::uint8_t> to_bytes(const std::string& layer,
                                              const Positions& positions);

    friend class GraphLayoutCommand;

    retroeng::editor::UndoStack& history_;
    std::map<std::string, Entry> layers_;
};

}  // namespace skynet::editor
