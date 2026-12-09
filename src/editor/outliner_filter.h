#pragma once

// Port of SkyNet.Edit/OutlinerFilter.cs: the outliner's search and kind chips.
// The text is words that must all match (case ignored):
//
//   @1234  @0x4d2     the entity's key
//   act:38 act:0x26   its act
//   type:37           a robot of enemy type 37
//   raptor  door      a part of its row label, kind or robot type name
//
// No chip on: every kind; chips on: only those kinds.

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "editor/editor_world.h"
#include "formats/map_file.h"

namespace skynet::editor {

class OutlinerFilter {
public:
    /// `robot_name` gives an enemy type's name ("" when none); empty: the AIS
    /// table's, mod robots included.
    explicit OutlinerFilter(std::function<std::string(int)> robot_name = {});

    /// The search text.
    const std::string& text() const { return text_; }
    void set_text(std::string value);

    /// The kinds the chips let through (empty: every kind).
    std::set<EntityKind>& kinds() { return kinds_; }
    const std::set<EntityKind>& kinds() const { return kinds_; }

    /// Whether anything is filtered out at all.
    bool is_active() const { return !words_.empty() || !kinds_.empty(); }

    /// Whether entity `e` of `map` passes the chips and every word.
    bool matches(const formats::MapFile& map,
                 const formats::MapEntity& entity) const;

    /// The entities of `entities` that match, in their order.
    std::vector<formats::MapEntity> matching(
        const formats::MapFile& map,
        const std::vector<formats::MapEntity>& entities) const;

    /// What "Select all matching" selects of `entities`: the matching keys not
    /// in `skip` (hidden or locked), in key order.
    std::vector<int> selection(const formats::MapFile& map,
                               const std::vector<formats::MapEntity>& entities,
                               const std::set<int>& skip) const;

private:
    bool word(const formats::MapFile& map, const formats::MapEntity& entity,
              EntityKind kind, const std::string& text) const;

    /// "1234" or "0x4d2"; null when neither.
    static std::optional<int> number(const std::string& text);
    static std::string default_robot_name(int type);

    std::function<std::string(int)> robot_name_;
    std::vector<std::string> words_;
    std::string text_;
    std::set<EntityKind> kinds_;
};

}  // namespace skynet::editor
