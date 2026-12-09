#pragma once

// Port of SkyNet.Edit/GraphView.cs: the types the node canvas shows, and the
// view it edits (GraphView). The trigger graph's own view is
// TriggerGraphView; the canvas is GraphCanvas.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::editor {

/// Which edge of a node a pin sits on: inputs left, outputs right.
enum class PinSide { In, Out };

/// How a node's parameter row is edited: a number, one of fixed choices, an
/// entity of the map, or text only.
enum class ParamKind { Number, Choice, Entity, Label };

/// How bad a graph issue is (its outline colour).
enum class IssueLevel { Warning, Error };

/// One value a choice or entity parameter can take, with its label.
struct ParamChoice {
    std::int64_t value = 0;
    std::string label;
};

/// A node's parameter row. `text` is the shown value where the number alone
/// says little (an entity's label, a label row's text).
struct CanvasParam {
    std::string key;
    std::string label;
    ParamKind kind = ParamKind::Number;
    std::int64_t value = 0;
    std::vector<ParamChoice> choices;
    std::optional<std::string> text;
};

/// A node as the canvas draws it: its title bar (kind colour), pins and
/// parameter rows, at `position` (its top left corner, graph units).
struct CanvasNode {
    int id = 0;
    std::string title;
    retroeng::Vec4 colour;
    retroeng::Vec2 position;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<CanvasParam> params;
};

/// A pin: node, side and index among that side's pins.
struct CanvasPin {
    int node = 0;
    PinSide side = PinSide::In;
    int index = 0;
};

inline bool operator==(const CanvasPin& a, const CanvasPin& b) {
    return a.node == b.node && a.side == b.side && a.index == b.index;
}
inline bool operator!=(const CanvasPin& a, const CanvasPin& b) {
    return !(a == b);
}

/// A link from output pin `from_pin` of one node to input pin `to_pin` of
/// another.
struct CanvasLink {
    int from_node = 0;
    int from_pin = 0;
    int to_node = 0;
    int to_pin = 0;

    /// The output pin the link leaves.
    CanvasPin from() const { return CanvasPin{from_node, PinSide::Out, from_pin}; }
    /// The input pin the link enters.
    CanvasPin to() const { return CanvasPin{to_node, PinSide::In, to_pin}; }

    /// The link between two pins of opposite sides, in either order.
    static CanvasLink between(const CanvasPin& a, const CanvasPin& b) {
        return a.side == PinSide::Out
                   ? CanvasLink{a.node, a.index, b.node, b.index}
                   : CanvasLink{b.node, b.index, a.node, a.index};
    }
};

inline bool operator==(const CanvasLink& a, const CanvasLink& b) {
    return a.from_node == b.from_node && a.from_pin == b.from_pin &&
           a.to_node == b.to_node && a.to_pin == b.to_pin;
}
inline bool operator!=(const CanvasLink& a, const CanvasLink& b) {
    return !(a == b);
}

/// A validation finding on a node.
struct CanvasIssue {
    int node = 0;
    IssueLevel level = IssueLevel::Warning;
    std::string text;
};

/// A kind of node the "add node" menu offers, under `category`.
struct CanvasNodeKind {
    std::string id;
    std::string label;
    std::string category;
};

/// One chain's verification result; `nodes` are the nodes it walks,
/// `problems` what failed, by node.
struct CanvasChain {
    std::string name;
    bool passed = false;
    std::string text;
    std::vector<int> nodes;
    std::vector<CanvasIssue> problems;
};

/// The graph the node canvas shows and edits. The canvas reads it every frame
/// and calls the edit methods once per finished gesture (a move on release,
/// not every frame), so each call can be one undo step. Edit methods return a
/// line for the log.
class GraphView {
public:
    virtual ~GraphView() = default;

    /// The nodes in draw order (later on top).
    virtual const std::vector<CanvasNode>& nodes() = 0;
    virtual const std::vector<CanvasLink>& links() = 0;
    virtual const std::vector<CanvasIssue>& issues() = 0;
    /// What the "add node" menu offers.
    virtual const std::vector<CanvasNodeKind>& kinds() = 0;

    virtual std::string connect(const CanvasLink& link) = 0;
    virtual std::string disconnect(const CanvasLink& link) = 0;
    /// Moves link `old` to `link`: one edit.
    virtual std::string relink(const CanvasLink& old_link,
                               const CanvasLink& link) = 0;
    /// Moves `nodes` by `delta` graph units.
    virtual std::string move(const std::vector<int>& nodes,
                             const retroeng::Vec2& delta) = 0;
    virtual std::string remove(const std::vector<int>& nodes) = 0;
    /// Adds a node of kind `kind` with its top left corner at `at`; its id,
    /// nullopt when none was added.
    virtual std::optional<int> add(const std::string& kind,
                                   const retroeng::Vec2& at) = 0;
    virtual std::string set_param(int node, const std::string& key,
                                  std::int64_t value) = 0;
    /// The entities an entity parameter can point at (the picker's rows).
    virtual std::vector<ParamChoice> targets(int node,
                                             const std::string& key) = 0;
    /// Runs the chains through the game's verifier.
    virtual std::vector<CanvasChain> verify() = 0;
};

}  // namespace skynet::editor
