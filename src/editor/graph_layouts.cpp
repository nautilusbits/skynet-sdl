#include "editor/graph_layouts.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "editor/trigger_graph.h"
#include "assets/mods/map_layer.h"

namespace skynet::editor {
namespace {

namespace fs = std::filesystem;

using retroeng::editor::UndoCommand;

// GraphLayout's node box (GraphLayout.cs): width, header, row and bottom.
constexpr float node_header = 24.0f;
constexpr float node_row = 22.0f;
constexpr float node_bottom = 6.0f;

// TriggerGraphView::Height: the "does" row, the act row (unless a marker),
// the next row and the parameter rows, plus one pin row.
float node_height(const GraphNode& node) {
    int rows = 1;
    if (node.body != NodeBody::Marker) {
        ++rows;
    }
    ++rows;
    rows += static_cast<int>(node.params.size());
    return node_header + (1 + static_cast<float>(rows)) * node_row + node_bottom;
}

void write_file(const std::string& path,
                const std::vector<std::uint8_t>& bytes) {
    const std::string temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot write " + temp);
        }
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    std::error_code error;
    fs::rename(temp, path, error);
    if (error) {
        fs::remove(path);
        fs::rename(temp, path);
    }
}

std::string join_keys(const std::map<int, retroeng::Vec2>& moves) {
    std::string text;
    for (const auto& [key, at] : moves) {
        (void)at;
        if (!text.empty()) {
            text += ',';
        }
        text += std::to_string(key);
    }
    return text;
}

}  // namespace

/// One layout edit; a drag's moves of the same nodes merge until end_drag().
class GraphLayoutCommand : public UndoCommand {
public:
    GraphLayoutCommand(GraphLayouts& owner, std::string layer, std::string label,
                       std::shared_ptr<const std::map<int, retroeng::Vec2>> before,
                       std::shared_ptr<const std::map<int, retroeng::Vec2>> after,
                       std::optional<std::string> merge)
        : owner_(owner),
          layer_(std::move(layer)),
          label_(std::move(label)),
          before_(std::move(before)),
          after_(std::move(after)),
          merge_(std::move(merge)) {}

    std::string label() const override { return label_; }
    void do_it() override { owner_.put(layer_, after_); }
    void undo() override { owner_.put(layer_, before_); }

    bool try_merge(const UndoCommand& next) override {
        if (!merge_) {
            return false;
        }
        const auto* other = dynamic_cast<const GraphLayoutCommand*>(&next);
        if (other == nullptr || other->merge_ != merge_ ||
            other->layer_ != layer_) {
            return false;
        }
        after_ = other->after_;
        return true;
    }

private:
    GraphLayouts& owner_;
    std::string layer_;
    std::string label_;
    std::shared_ptr<const std::map<int, retroeng::Vec2>> before_;
    std::shared_ptr<const std::map<int, retroeng::Vec2>> after_;
    std::optional<std::string> merge_;
};

GraphLayouts::GraphLayouts(retroeng::editor::UndoStack& history)
    : history_(history) {}

std::string GraphLayouts::path_of(const std::string& layer) {
    return "editor/" + layer + ".graph.json";
}

GraphLayouts::Entry& GraphLayouts::get(const std::string& layer) {
    const auto found = layers_.find(layer);
    if (found != layers_.end()) {
        return found->second;
    }
    return layers_
        .emplace(layer,
                 Entry{std::make_shared<const Positions>(),
                       std::make_shared<const Positions>()})
        .first->second;
}

void GraphLayouts::put(const std::string& layer,
                       std::shared_ptr<const Positions> value) {
    get(layer).now = std::move(value);
    if (changed) {
        changed(layer);
    }
}

const std::map<int, retroeng::Vec2>& GraphLayouts::stored(
    const std::string& layer) {
    return *get(layer).now;
}

std::map<int, retroeng::Vec2> GraphLayouts::resolve(const TriggerGraph& graph) {
    const Positions& stored_positions = *get(graph.layer).now;
    const Positions automatic = auto_layout(graph);
    std::map<int, retroeng::Vec2> result;
    for (const GraphNode& node : graph.nodes) {
        const auto found = stored_positions.find(node.id);
        result[node.id] =
            found != stored_positions.end() ? found->second : automatic.at(node.id);
    }
    return result;
}

void GraphLayouts::move(const std::string& layer,
                        const std::map<int, retroeng::Vec2>& moves) {
    const auto before = get(layer).now;
    auto after = std::make_shared<Positions>(*before);
    for (const auto& [key, at] : moves) {
        (*after)[key] = at;
    }
    const std::string merge = "move " + layer + " " + join_keys(moves);
    history_.execute(std::make_unique<GraphLayoutCommand>(
        *this, layer, "Move nodes", before, std::move(after), merge));
}

std::unique_ptr<UndoCommand> GraphLayouts::place(
    const std::string& layer, const std::map<int, retroeng::Vec2>& moves) {
    const auto before = get(layer).now;
    auto after = std::make_shared<Positions>(*before);
    for (const auto& [key, at] : moves) {
        (*after)[key] = at;
    }
    auto command = std::make_unique<GraphLayoutCommand>(
        *this, layer, "Place nodes", before, std::move(after), std::nullopt);
    command->do_it();
    return command;
}

void GraphLayouts::reset(const std::string& layer) {
    const auto before = get(layer).now;
    if (before->empty()) {
        return;
    }
    history_.execute(std::make_unique<GraphLayoutCommand>(
        *this, layer, "Auto layout", before,
        std::make_shared<const Positions>(), std::nullopt));
}

std::map<int, retroeng::Vec2> GraphLayouts::auto_layout(
    const TriggerGraph& graph) {
    // The links that close a loop, found by walking from the starts and then
    // from any node left, are dropped first so the rest is acyclic.
    std::set<int> back;
    std::set<int> seen;
    std::vector<int> order;
    for (const GraphNode& node : graph.nodes) {
        if (node.in.empty()) {
            order.push_back(node.id);
        }
    }
    for (const GraphNode& node : graph.nodes) {
        order.push_back(node.id);
    }
    for (const int start : order) {
        std::set<int> path;
        int id = start;
        for (;;) {
            if (!seen.insert(id).second || !path.insert(id).second) {
                break;
            }
            const GraphNode* node = graph.node(id);
            const int next = node != nullptr ? node->next : -1;
            if (graph.node(next) == nullptr) {
                break;
            }
            if (path.count(next) != 0) {
                back.insert(id);
                break;
            }
            id = next;
        }
    }

    // Kahn's order over the remaining links: a node's column is one past its
    // furthest predecessor.
    std::map<int, int> column;
    std::map<int, int> waiting;
    for (const GraphNode& node : graph.nodes) {
        column[node.id] = 0;
        int count = 0;
        for (const int from : node.in) {
            if (graph.node(from) != nullptr && back.count(from) == 0) {
                ++count;
            }
        }
        waiting[node.id] = count;
    }
    std::vector<int> ready;
    for (const GraphNode& node : graph.nodes) {
        if (waiting[node.id] == 0) {
            ready.push_back(node.id);
        }
    }
    std::sort(ready.begin(), ready.end());
    std::queue<int> queue;
    for (const int id : ready) {
        queue.push(id);
    }
    while (!queue.empty()) {
        const int id = queue.front();
        queue.pop();
        const GraphNode* node = graph.node(id);
        const int next = node != nullptr ? node->next : -1;
        if (back.count(id) != 0 || graph.node(next) == nullptr) {
            continue;
        }
        column[next] = std::max(column[next], column[id] + 1);
        if (--waiting[next] == 0) {
            queue.push(next);
        }
    }

    // The connected groups (links either way), each in key order of its
    // lowest node.
    std::vector<std::vector<int>> groups;
    std::set<int> grouped;
    for (const GraphNode& node : graph.nodes) {
        if (!grouped.insert(node.id).second) {
            continue;
        }
        std::vector<int> group;
        std::vector<int> stack{node.id};
        while (!stack.empty()) {
            const int id = stack.back();
            stack.pop_back();
            group.push_back(id);
            const GraphNode* at = graph.node(id);
            if (at == nullptr) {
                continue;
            }
            std::vector<int> others = at->in;
            others.push_back(at->next);
            for (const int other : others) {
                if (graph.node(other) != nullptr && grouped.insert(other).second) {
                    stack.push_back(other);
                }
            }
        }
        groups.push_back(std::move(group));
    }

    std::map<int, retroeng::Vec2> result;
    float top = 0.0f;
    for (const std::vector<int>& group : groups) {
        std::vector<int> sorted = group;
        std::sort(sorted.begin(), sorted.end(), [&](int a, int b) {
            if (column[a] != column[b]) {
                return column[a] < column[b];
            }
            return a < b;
        });
        // Each column's next free y: a node goes there, the next one a gap
        // under its bottom.
        std::map<int, float> free_at;
        for (const int id : sorted) {
            float& next_free = free_at[column[id]];
            const float y = next_free;
            const GraphNode* node = graph.node(id);
            next_free =
                y + (node != nullptr ? node_height(*node) : node_row) + row_gap;
            result[id] = retroeng::Vec2(static_cast<float>(column[id]) * column_width,
                                        top + y);
        }
        float band = 0.0f;
        for (const auto& [col, height] : free_at) {
            (void)col;
            band = std::max(band, height);
        }
        top += band;
    }
    return result;
}

void GraphLayouts::load(const retroeng::VirtualFileSystem* vfs,
                        const std::string& layer) {
    if (vfs == nullptr || !mods::MapLayer::is_layer_name(layer)) {
        return;
    }
    const std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(path_of(layer));
    if (!bytes) {
        return;
    }
    try {
        const auto positions = std::make_shared<const Positions>(parse(*bytes));
        get(layer) = Entry{positions, positions};
    } catch (const retroeng::JsonDataException& e) {
        retroeng::Log::warn("Edit", path_of(layer) + ": " + e.what() +
                                        "; laying the graph out afresh");
    }
}

std::vector<std::string> GraphLayouts::save(const std::string& mod_folder,
                                            LayoutSave which) {
    std::vector<std::string> written;
    for (const auto& [layer, entry] : layers_) {
        const bool is_changed = entry.now != entry.saved;
        if (!(is_changed || (which == LayoutSave::NonEmpty && !entry.now->empty()))) {
            continue;
        }
        const std::string path =
            (fs::path(mod_folder) / path_of(layer)).string();
        fs::create_directories(fs::path(path).parent_path());
        write_file(path, to_bytes(layer, *entry.now));
        written.push_back(path_of(layer));
    }
    return written;
}

void GraphLayouts::mark_saved() {
    for (auto& [layer, entry] : layers_) {
        (void)layer;
        entry.saved = entry.now;
    }
}

GraphLayouts::Positions GraphLayouts::parse(
    const std::vector<std::uint8_t>& bytes) {
    const retroeng::JsonItem root =
        retroeng::JsonItem::parse(
            std::string_view(reinterpret_cast<const char*>(bytes.data()),
                             bytes.size()))
            .as_object();
    const retroeng::JsonItem& format = root.member("format");
    if (format.as_string() != format_name) {
        throw format.error(std::string("expected \"") + format_name + "\"");
    }
    const retroeng::JsonItem& version_item = root.member("version");
    if (version_item.as_int() != version) {
        throw version_item.error("version " + std::to_string(version) +
                                 " is the one this build reads");
    }

    Positions positions;
    for (const retroeng::JsonPtr& node : root.member("nodes").items()) {
        const int key = node->member("key").as_int(1, std::numeric_limits<int>::max());
        positions[key] = retroeng::Vec2(
            static_cast<float>(node->member("x").as_int()),
            static_cast<float>(node->member("y").as_int()));
    }
    return positions;
}

std::vector<std::uint8_t> GraphLayouts::to_bytes(
    const std::string& layer, const Positions& positions) {
    retroeng::JsonItem root = retroeng::JsonItem::new_object();
    root.add("format", format_name);
    root.add("version", version);
    root.add("layer", layer);
    retroeng::JsonItem nodes = retroeng::JsonItem::new_array();
    for (const auto& [key, at] : positions) {
        retroeng::JsonItem node = retroeng::JsonItem::new_object();
        node.add("key", key);
        node.add("x", static_cast<int>(std::lround(at.x)));
        node.add("y", static_cast<int>(std::lround(at.y)));
        nodes.add(std::move(node));
    }
    root.add("nodes", std::move(nodes));
    retroeng::JsonWriter writer(true);
    root.write_to(writer);
    std::string text = writer.take_text();
    text += '\n';
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

}  // namespace skynet::editor
