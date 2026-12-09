#pragma once

// Port of SkyNet.Edit/OutlinerStates.cs: the outliner's hidden and locked
// entities per layer. A hidden one is not drawn in the view; a hidden or locked
// one is not picked there. Editor-only, an undo step each change, saved beside
// the graph layouts as editor/<layer>.outliner.json.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/graph_layouts.h"
#include "formats/map_file.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::editor {

class EditDocument;

/// An outliner toggle of an entity (Unreal's eye and lock).
enum class EntityFlag { Hidden, Locked };

/// A toggle's value.
enum class FlagValue { Off, On };

/// The outliner's hidden and locked entities per layer.
class OutlinerStates {
public:
    static constexpr const char* format_name = "skynet-outliner";
    static constexpr int version = 1;

    explicit OutlinerStates(retroeng::editor::UndoStack& history);

    /// Raised with the layer's name when its toggles change (a click, an undo).
    std::function<void(const std::string&)> changed;

    /// The file's path in a mod.
    static std::string path_of(const std::string& layer);

    /// The keys of `layer` with `flag` on.
    const std::set<int>& of(const std::string& layer, EntityFlag flag);

    /// Whether entity `key` of `layer` has `flag` on.
    bool has(const std::string& layer, int key, EntityFlag flag);

    /// The keys a click in the view goes through: hidden or locked.
    std::set<int> unpickable(const std::string& layer);

    /// Sets `flag` of `keys`, one undo step (none when nothing changes).
    void set(const std::string& layer, const std::set<int>& keys,
             EntityFlag flag, FlagValue value);

    /// The map `layer` plays without its `hidden` entities (what the view
    /// shows): an added one's edits left out, a base one deleted. The whole
    /// map, logged, when that does not apply.
    static formats::MapFile without(EditDocument& doc, const std::string& layer,
                                    const std::set<int>& hidden);

    /// Reads `layer`'s file from the mods (none, or one that does not read:
    /// nothing toggled, logged).
    void load(const retroeng::VirtualFileSystem* vfs,
              const std::string& layer);

    /// Writes the toggles into mod folder `mod_folder`: the changed layers, or
    /// every non-empty one; a layer toggled back to nothing has its file
    /// removed. The paths written.
    std::vector<std::string> save(const std::string& mod_folder,
                                  LayoutSave which);

    /// The toggles were written as they are now.
    void mark_saved();

private:
    struct State {
        std::set<int> hidden;
        std::set<int> locked;

        bool is_empty() const { return hidden.empty() && locked.empty(); }
        const std::set<int>& of(EntityFlag flag) const {
            return flag == EntityFlag::Hidden ? hidden : locked;
        }
        std::shared_ptr<const State> with(EntityFlag flag,
                                          std::set<int> keys) const;
    };

    struct Entry {
        std::shared_ptr<const State> now;
        std::shared_ptr<const State> saved;
    };

    Entry& get(const std::string& layer);
    void put(const std::string& layer, std::shared_ptr<const State> value);

    static State parse(const std::vector<std::uint8_t>& bytes);
    static std::vector<std::uint8_t> to_bytes(const std::string& layer,
                                              const State& state);

    friend class OutlinerStateCommand;

    retroeng::editor::UndoStack& history_;
    std::map<std::string, Entry> layers_;
};

}  // namespace skynet::editor
