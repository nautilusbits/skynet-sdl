#pragma once

// Port of SkyNet.Edit/TriggerGraph.cs, TriggerChains.cs, TriggerGraphEdits.cs and
// the parts of tools/SkyNet.Verify the editor's graph reads: the act catalogue,
// the trigger graph of an edited layer, its checks and its edits.

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "world/behaviour/act_rules.h"

namespace skynet::editor {


class EditDocument;

/// Where an act's handler comes from: SKYNET.EXE's table, or the port alone.
enum class ActOrigin { Dos, Port };

/// A node parameter's value type: a number, one state bit, a map number, or
/// text (fixed only).
enum class ParamType { Int, Bool, Map, Text };

/// What record carries a node: a mesh (variant 1), a light (2), a sprite (3),
/// a placement marker.
enum class NodeBody { Mesh, Light, Sprite, Marker };

/// What a new node is made of: an invisible logic sprite, or a mesh with a
/// model name.
enum class NewNodeBody { Logic, Mesh };

/// How bad a validation row is.
enum class ValidationLevel { Error, Warning, Info };

/// The colour group a link line takes: the act family of the record it leaves.
enum class LinkFamily {
    Trigger,
    Mover,
    Light,
    Exit,
    Mission,
    Destruction,
    Sound,
    Other
};

/// What happens to the links into a deleted node: they go on to its next
/// (splice), or end (cut).
enum class Rewire { Splice, Cut };

/// One parameter of a node: its name, type and value, the range it may take,
/// and the map layer field it writes (`mask`: the state bit a Bool stands for).
/// No field: the act id fixes it.
struct GraphParam {
    std::string name;
    ParamType type = ParamType::Int;
    int value = 0;
    int min = 0;
    int max = 0;
    std::optional<std::string> field;
    int mask = 0;
    std::string text;

    bool read_only() const { return !field.has_value(); }

    /// The field's raw value for `wanted`: a Bool sets or clears its bit in
    /// `state`.
    int raw(int state, int wanted) const {
        return type == ParamType::Bool
                   ? (wanted != 0 ? state | mask : state & ~mask)
                   : wanted;
    }
};

/// One act of the catalogue: id, name ("0x3F slide X +64"), handler family,
/// origin and the parameters its id fixes.
struct ActInfo {
    int id = 0;
    std::string name;
    behaviour::ActKind kind = behaviour::ActKind::None;
    LinkFamily family = LinkFamily::Other;
    ActOrigin origin = ActOrigin::Dos;
    std::vector<GraphParam> fixed;
};

/// Where an exit node leads: the mission's link (instance, or back) or the
/// record's own map and set.
struct GraphExit {
    int map = 0;
    int arrival = 0;
    std::optional<std::string> instance;
    bool back = false;
    bool mission_link = false;
};

/// One node of the trigger graph: a record that fires or is fired.
struct GraphNode {
    int id = 0;
    std::string title;
    std::string label;
    NodeBody body = NodeBody::Sprite;
    int act = 0;
    ActInfo info;
    std::vector<std::string> modes;
    std::vector<GraphParam> params;
    int next = -1;
    std::vector<int> in;
    std::optional<GraphExit> exit;

    LinkFamily family() const {
        return body == NodeBody::Marker ? LinkFamily::Other : info.family;
    }
    /// True when the player sets it off itself (any mode but "chain").
    bool is_source() const;
    const GraphParam* param(std::string_view name) const;
};

/// A link of the graph: `from`'s next is `to`.
struct GraphEdge {
    int from = 0;
    int to = 0;
    LinkFamily family = LinkFamily::Other;
};

/// One problem of the graph.
struct GraphIssue {
    ValidationLevel level = ValidationLevel::Info;
    std::string code;
    int node = 0;
    std::string text;
};

/// The SkyNET act catalogue for the graph's act picker.
class ActCatalog {
public:
    /// Every known act, in id order.
    static const std::vector<ActInfo>& all();
    /// The act `id`, an undecoded one included.
    static const ActInfo& info(int id);
    /// True when the handler table decodes `id`.
    static bool is_known(int id);
};

/// The trigger chains of a map as the editor shows them.
class TriggerChains {
public:
    /// An act id as "0x3F slide X +64".
    static std::string act_name(int act);
    /// What act `act` does, in a few words.
    static std::string act_text(int act);
    /// An act id for the panels, its words first: "slide X +64  (0x3F)".
    static std::string act_title(int act);
    /// Every act id the table knows, in id order.
    static const std::vector<int>& known_acts();
    /// The line colour group of a link leaving a record with act `act`.
    static LinkFamily family(int act);
    /// A family's line colour (RGBA 0-1).
    static std::array<float, 4> colour(LinkFamily family);
    /// The record's next link when it leads to an entity of the map; -1
    /// otherwise.
    static int next_of(const formats::MapFile& map,
                       const formats::MapEntity& entity);
    /// The records whose next link is `key`, in file order.
    static std::vector<int> incoming(const formats::MapFile& map, int key);
    /// The chain through `key`: back along the incoming links to the head, then
    /// forward to the end or a record already in it. `at` is `key`'s index.
    static std::vector<int> chain(const formats::MapFile& map, int key, int& at);
    struct Link {
        int from = 0;
        int to = 0;
        LinkFamily family = LinkFamily::Other;
    };
    /// Every link of the map, in file order.
    static std::vector<Link> links(const formats::MapFile& map);
    /// A record's line in the chain list: key, kind and act.
    static std::string label(const formats::MapFile& map,
                             const formats::MapEntity& entity);
    /// An arrow's line vertices from `a` to `b`.
    static void arrow(std::vector<retroeng::Vec3>& into, retroeng::Vec3 a,
                      retroeng::Vec3 b, float head = 48.0f);
};

/// The verifier's node enumeration, as the graph reads it.
class TriggerVerifier {
public:
    /// The node set of the map: the records the graph shows, by key.
    static std::map<int, const formats::MapEntity*> nodes(
        const formats::MapFile& map);
    /// The records a next link leads to.
    static std::set<int> incoming(const formats::MapFile& map);
    /// The Godot rule kind of a record, in its snake-case spelling.
    static std::string kind_name(const formats::MapEntity& entity);
    /// The ways the player sets a record off.
    static std::vector<std::string> modes(const formats::MapEntity& entity,
                                          const std::string& kind,
                                          bool has_incoming);
};

/// A chain the layer adds, changes or removes against its DOS map.
struct ChainChange {
    std::string layer;
    int head = 0;
    std::string what;
    std::vector<int> keys;
};

/// The next-link cycles of a map that nothing leads into and nothing starts.
struct DeadLoop {
    int head = 0;
    int count = 0;
};

/// The next-link cycles of `map` that no record outside leads into and no
/// record in starts.
std::vector<DeadLoop> dead_loops(const formats::MapFile& map);

/// The chains of `layer` that differ from its base map.
std::vector<ChainChange> graph_diff(const std::string& layer,
                                    const formats::MapFile& base,
                                    const formats::MapFile& map);

/// The graph's checks.
std::vector<GraphIssue> graph_checks_run(const EditDocument& doc,
                                         const std::optional<std::string>& instance,
                                         const formats::MapFile& map,
                                         const std::vector<GraphNode>& nodes);

/// The trigger graph of one layer of the edited mission.
class TriggerGraph {
public:
    static constexpr const char* unknown_act = "act";
    static constexpr const char* dangling = "next";
    static constexpr const char* self_link = "self";
    static constexpr const char* dead_loop_code = "loop";
    static constexpr const char* range_code = "range";
    static constexpr const char* light_act = "light";
    static constexpr const char* actor_cut = "actor";
    static constexpr const char* unfired = "unfired";
    static constexpr const char* exit_target = "exit";

    std::string layer;
    int map_number = 0;
    /// The nodes in key order.
    std::vector<GraphNode> nodes;
    /// The links between nodes, in key order of their source.
    std::vector<GraphEdge> edges;
    /// The problems: errors first, then warnings and info, each in node order.
    std::vector<GraphIssue> issues;

    const GraphNode* node(int id) const;

    /// The graph of `layer` as it is now.
    static TriggerGraph build(EditDocument& doc, const std::string& layer);
};

/// An entity's node parameters as the graph shows them: the act's fixed
/// parameters and the fields the record carries (none for a marker).
std::vector<GraphParam> graph_params(const formats::MapEntity& entity);

/// The graph's edits: each one undo step on the document.
class GraphEdits {
public:
    static void connect(EditDocument& doc, const std::string& layer, int from,
                        int to);
    static void disconnect(EditDocument& doc, const std::string& layer,
                           int from);
    /// Gives node id act act (a mesh without a link record gets one).
    static void set_act(EditDocument& doc, const std::string& layer, int id,
                        int act);
    static void set_param(EditDocument& doc, const std::string& layer, int id,
                          const std::string& name, int value);
    /// Adds a node with act act at DOS position (x, y, z): a logic sprite (the
    /// sprite the map's own trigger sprites use) or a mesh of model model. A
    /// trigger (use gate, proximity, relay) starts armed. Its key.
    static int add_node(EditDocument& doc, const std::string& layer, int act,
                        NewNodeBody body, int x, int y, int z,
                        const std::optional<std::string>& model = std::nullopt);
    /// Deletes node id; the links into it go on to its next or end (rewire).
    /// One undo step.
    static void delete_node(EditDocument& doc, const std::string& layer, int id,
                            Rewire rewire);
};

}  // namespace skynet::editor
