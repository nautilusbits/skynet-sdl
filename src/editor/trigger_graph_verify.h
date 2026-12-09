#pragma once

// Port of SkyNet.Edit/TriggerGraphVerify.cs: the trigger graph's verify hook
// (editor plan step T8). The chains of a layer that differ from its DOS map
// (graph_diff) are each fired on a fresh, headless copy of the edited map by
// TriggerFire; nothing of the document changes.

#include <string>
#include <utility>
#include <vector>

#include "formats/map_file.h"

namespace skynet::formats {
class TransfrmPrs;
}

namespace skynet::editor {

class EditDocument;

/// One start of a chain fired on the edited map: how it was set off, the
/// effects in the verifier's vocabulary, the records it moved, lit, broke or
/// started (reached), the movers and lights its chain walk passes that did
/// nothing (missed), the objectives ([M1] = 1), hints, exits ("exit212/0") and
/// a fail it caused.
struct SourceRun {
    int source = 0;
    std::string mode;
    std::vector<std::string> effects;
    std::vector<int> reached;
    std::vector<int> missed;
    std::vector<int> objectives;
    std::vector<int> hints;
    std::vector<std::string> exits;
    bool fails = false;

    /// "use @0773f: exit MAP.212 set 0, sound 40; reaches 2".
    std::string summary() const;
};

/// A chain the layer adds or changes (or removes) against its DOS map, and
/// each of its starts fired.
struct ChainVerdict {
    int head = 0;
    std::string what;
    std::vector<int> keys;
    std::vector<SourceRun> runs;

    /// True when no start does nothing or fails the mission, and each reaches
    /// the movers and lights its walk passes.
    bool passed() const { return problems().empty(); }

    /// What went wrong, by node: a start that does nothing or fails the
    /// mission, a record a start's walk passes but does not reach
    /// ("@07851 not reached from @077f3").
    std::vector<std::pair<int, std::string>> problems() const;
};

/// The trigger graph's verify hook: every chain of a layer, each start fired.
class GraphVerify {
public:
    /// Every edited chain of `layer`, its starts fired.
    static std::vector<ChainVerdict> edited(EditDocument& doc,
                                            const std::string& layer,
                                            const formats::TransfrmPrs& transfrm);

    /// Every chain of `layer`: the verifier's nodes grouped by chain, each
    /// chain's starts fired (a start several chains share fired once), named
    /// as graph_diff names an edited one ("added", "changed"), else "chain"; a
    /// removed chain listed without runs.
    static std::vector<ChainVerdict> all(EditDocument& doc,
                                         const std::string& layer,
                                         const formats::TransfrmPrs& transfrm);

    /// The chain through record `key` of `map`, its starts fired.
    static ChainVerdict chain(const formats::MapFile& map,
                              const formats::TransfrmPrs& transfrm, int key);
};

}  // namespace skynet::editor
