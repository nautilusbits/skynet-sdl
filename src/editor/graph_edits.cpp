// GraphEdits: the trigger graph's edits, each one undo step of the document.

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <string>

#include "editor/edit_document.h"
#include "editor/trigger_graph.h"
#include "editor/trigger_text.h"

namespace skynet::editor {

namespace {

using behaviour::ActKind;
using behaviour::ActRules;
using formats::MapEntity;
using formats::MapFile;
using trigger_text::hex2;
using trigger_text::number;

}  // namespace

namespace {

const MapEntity& entity_at(const MapFile& map, int key) {
    const MapEntity* e = map.try_get_entity_at(key);
    if (e == nullptr) {
        throw mods::MapLayerException("@" + number(key) +
                                      ": the map has no entity under that key");
    }
    return *e;
}

// The sprite index the map's own logic sprites (variant 3, not a marker, with
// an act) use most; the shipped maps' trigger sprite when the map has none.
int logic_sprite(const MapFile& map) {
    constexpr int shipped_logic = 26006;
    std::map<int, int> counts;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != formats::MapEntityVariant::Sprite ||
            e.marker_type >= 0 || e.act_type <= 0) {
            continue;
        }
        const ActKind kind = ActRules::rule(e.act_type).kind;
        if (kind == ActKind::ProxGate || kind == ActKind::SoundCue ||
            kind == ActKind::Exit) {
            ++counts[e.sprite_index];
        }
    }
    int best = shipped_logic;
    int best_count = 0;
    for (const auto& [sprite, count] : counts) {
        if (count > best_count || (count == best_count && sprite < best)) {
            best = sprite;
            best_count = count;
        }
    }
    return best;
}

}  // namespace

void GraphEdits::connect(EditDocument& doc, const std::string& layer, int from,
                         int to) {
    const MapFile& map = doc.map(layer);
    entity_at(map, from);
    entity_at(map, to);
    if (from == to) {
        throw mods::MapLayerException("@" + number(from) +
                                      ": a record cannot lead to itself");
    }
    doc.end_drag();
    doc.edit_link(layer, from, std::nullopt, to, std::nullopt, std::nullopt);
}

void GraphEdits::disconnect(EditDocument& doc, const std::string& layer,
                            int from) {
    if (entity_at(doc.map(layer), from).link_next == 0) {
        return;
    }
    doc.end_drag();
    doc.edit_link(layer, from, std::nullopt, 0, std::nullopt, std::nullopt);
}

void GraphEdits::set_act(EditDocument& doc, const std::string& layer, int id,
                         int act) {
    const MapEntity& e = entity_at(doc.map(layer), id);
    if (e.marker_type >= 0) {
        throw mods::MapLayerException(
            "@" + number(id) + ": a marker's act byte is its robot type");
    }
    if (!ActCatalog::is_known(act)) {
        throw mods::MapLayerException("act " + hex2(act) +
                                      " is not in the act table");
    }
    doc.end_drag();
    doc.edit_link(layer, id, act, std::nullopt, std::nullopt, std::nullopt);
}

void GraphEdits::set_param(EditDocument& doc, const std::string& layer, int id,
                           const std::string& name, int value) {
    const MapFile& map = doc.map(layer);
    const MapEntity& e = entity_at(map, id);
    const TriggerGraph graph = TriggerGraph::build(doc, layer);
    const GraphNode* node = graph.node(id);
    if (node == nullptr) {
        throw mods::MapLayerException("@" + number(id) +
                                      " is not a node of the graph");
    }
    const GraphParam* p = node->param(name);
    if (p == nullptr) {
        throw mods::MapLayerException("@" + number(id) +
                                      " has no parameter \"" + name + "\"");
    }
    if (p->read_only()) {
        throw mods::MapLayerException("\"" + name +
                                      "\" is fixed by the act; change the "
                                      "act");
    }
    if (value < p->min || value > p->max) {
        throw mods::MapLayerException(name + " " + number(value) + " is not " +
                                      number(p->min) + "-" + number(p->max));
    }
    const std::string field = *p->field;
    const int raw = p->raw(e.state_byte, value);
    doc.end_drag();
    doc.set_fields(layer, id, {{field, raw}}, std::nullopt, "Set " + name);
}

int GraphEdits::add_node(EditDocument& doc, const std::string& layer, int act,
                         NewNodeBody body, int x, int y, int z,
                         const std::optional<std::string>& model) {
    if (!ActCatalog::is_known(act)) {
        throw mods::MapLayerException("act " + hex2(act) +
                                      " is not in the act table");
    }
    const ActKind kind = ActRules::rule(act).kind;
    std::map<std::string, int> fields{
        {"x", x},
        {"y", y},
        {"z", z},
        {"act", act},
        {"state", kind == ActKind::ProxGate || kind == ActKind::ProxChain ||
                          kind == ActKind::Relay
                      ? 1
                      : 0},
    };
    if (body == NewNodeBody::Mesh) {
        if (!model ||
            model->find_first_not_of(" \t\r\n") == std::string::npos) {
            throw mods::MapLayerException("a mesh node needs a model name");
        }
        fields["variant"] = static_cast<int>(formats::MapEntityVariant::Mesh);
        std::string name = *model;
        while (!name.empty() && (name.back() == ' ' || name.back() == '\t' ||
                                 name.back() == '\r' || name.back() == '\n')) {
            name.pop_back();
        }
        const std::size_t first = name.find_first_not_of(" \t\r\n");
        name = first == std::string::npos ? "" : name.substr(first);
        for (char& c : name) {
            if (c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
        }
        doc.end_drag();
        return doc.add_entity(layer, fields, name);
    }

    fields["variant"] = static_cast<int>(formats::MapEntityVariant::Sprite);
    fields["sprite"] = logic_sprite(doc.map(layer));
    doc.end_drag();
    return doc.add_entity(layer, fields, std::nullopt);
}

void GraphEdits::delete_node(EditDocument& doc, const std::string& layer,
                             int id, Rewire rewire) {
    const MapFile& map = doc.map(layer);
    const MapEntity& e = entity_at(map, id);
    const int next = rewire == Rewire::Splice
                         ? std::max(0, TriggerChains::next_of(map, e))
                         : 0;
    doc.end_drag();
    doc.group("Delete node", [&] {
        for (const int from : TriggerChains::incoming(map, id)) {
            doc.edit_link(layer, from, std::nullopt, from == next ? 0 : next,
                          std::nullopt, std::nullopt);
        }
        doc.delete_entity(layer, id);
    });
}

// The parameters of a record as a node: those its act id fixes, then the
// record's own.

}  // namespace skynet::editor
