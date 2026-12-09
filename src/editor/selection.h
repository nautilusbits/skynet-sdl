#pragma once

// The selected outliner items: the primary one, and the rest of a multiple
// selection of entities of the same instance.

#include <optional>
#include <string>
#include <vector>

#include "editor/editor_world.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditorSession;
class ShownLevel;

class Selection {
public:
    Selection(EditorSession& session, ShownLevel& shown)
        : session_(session), shown_(shown) {}

    const std::optional<OutlinerItem>& primary() const { return primary_; }
    /// The rest of a multiple selection (the Details panel edits them
    /// together).
    const std::vector<OutlinerItem>& extra() const { return extra_; }

    /// Selects an outliner item; the outliner shows its row.
    void select(const OutlinerItem& item);
    /// The primary item alone changed: the rest stay, no row is shown.
    void set_primary(const OutlinerItem& item) { primary_ = item; }
    void clear_extra() { extra_.clear(); }
    void clear();
    /// The keys of `instance` selected, the first primary.
    void set(const std::string& instance, const std::vector<int>& keys);
    /// The keys of the shown level selected, the first primary; the outliner
    /// shows its row.
    void select_keys(const std::vector<int>& keys);

    /// Adds `item` to the selection (it becomes the primary); false when the
    /// modifier that does that is not held.
    bool add(const OutlinerItem& item);
    /// Adds `item` to the selection of its instance or takes it out.
    void toggle(const OutlinerItem& item);

    /// A pick in the view selected a row: the outliner scrolls to it once.
    bool reveal() const { return reveal_; }
    void revealed() { reveal_ = false; }

    /// The primary selection's instance and entity; false with nothing
    /// selected.
    bool entity(std::string& instance, const formats::MapEntity*& entity) const;
    /// Every selected entity of the shown instance; false with none.
    bool entities(const std::string& instance,
                  std::vector<formats::MapEntity>& entities) const;
    /// The selected keys of the shown level (primary first); empty: none.
    std::vector<int> keys(std::string& layer) const;

private:
    EditorSession& session_;
    ShownLevel& shown_;
    std::optional<OutlinerItem> primary_;
    std::vector<OutlinerItem> extra_;
    bool reveal_ = false;
};

}  // namespace skynet::editor
