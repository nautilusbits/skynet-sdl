#include "editor/graph_layout.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace skynet::editor {

namespace {

float component_min(float a, float b) { return std::min(a, b); }
float component_max(float a, float b) { return std::max(a, b); }

retroeng::Vec2 vec_min(const retroeng::Vec2& a, const retroeng::Vec2& b) {
    return retroeng::Vec2{component_min(a.x, b.x), component_min(a.y, b.y)};
}

retroeng::Vec2 vec_max(const retroeng::Vec2& a, const retroeng::Vec2& b) {
    return retroeng::Vec2{component_max(a.x, b.x), component_max(a.y, b.y)};
}

}  // namespace

int GraphLayout::pin_rows(const CanvasNode& node) {
    return std::max(static_cast<int>(node.inputs.size()),
                    static_cast<int>(node.outputs.size()));
}

retroeng::Vec2 GraphLayout::size(const CanvasNode& node) {
    return retroeng::Vec2{
        width, header + (static_cast<float>(pin_rows(node)) +
                         static_cast<float>(node.params.size())) *
                            row +
                   bottom};
}

retroeng::Vec2 GraphLayout::pin(const CanvasNode& node, PinSide side,
                                int index, const retroeng::Vec2& offset) {
    return node.position + offset +
           retroeng::Vec2{side == PinSide::In ? 0.0f : width,
                          header + (static_cast<float>(index) + 0.5f) * row};
}

retroeng::Vec2 GraphLayout::param_row(const CanvasNode& node, int index,
                                      const retroeng::Vec2& offset) {
    return node.position + offset +
           retroeng::Vec2{0.0f, header + (static_cast<float>(pin_rows(node)) +
                                          static_cast<float>(index)) *
                                     row};
}

GraphCurve GraphLayout::curve(const retroeng::Vec2& from,
                              const retroeng::Vec2& to) {
    const float tangent =
        std::max(std::fabs(to.x - from.x) * tangent_share, min_tangent);
    return GraphCurve{from, from + retroeng::Vec2{tangent, 0.0f},
                      to - retroeng::Vec2{tangent, 0.0f}, to};
}

std::optional<CanvasPin> GraphLayout::hit_pin(
    const std::vector<CanvasNode>& nodes, const retroeng::Vec2& at, float zoom,
    const std::function<retroeng::Vec2(int)>& offset) {
    const float reach = std::max(pin_radius * pin_reach, min_pin_pixels / zoom);
    for (int i = static_cast<int>(nodes.size()) - 1; i >= 0; --i) {
        const CanvasNode& node = nodes[static_cast<std::size_t>(i)];
        const retroeng::Vec2 shift =
            offset ? offset(node.id) : retroeng::Vec2{};
        if (const std::optional<CanvasPin> out = hit(
                node, PinSide::Out, static_cast<int>(node.outputs.size()), at,
                reach, shift)) {
            return out;
        }
        if (const std::optional<CanvasPin> in = hit(
                node, PinSide::In, static_cast<int>(node.inputs.size()), at,
                reach, shift)) {
            return in;
        }
    }
    return std::nullopt;
}

std::optional<CanvasPin> GraphLayout::hit(const CanvasNode& node, PinSide side,
                                          int count,
                                          const retroeng::Vec2& at,
                                          float reach,
                                          const retroeng::Vec2& shift) {
    for (int k = 0; k < count; ++k) {
        if (retroeng::distance(pin(node, side, k, shift), at) <= reach) {
            return CanvasPin{node.id, side, k};
        }
    }
    return std::nullopt;
}

std::optional<int> GraphLayout::hit_node(
    const std::vector<CanvasNode>& nodes, const retroeng::Vec2& at,
    const std::function<retroeng::Vec2(int)>& offset) {
    for (int i = static_cast<int>(nodes.size()) - 1; i >= 0; --i) {
        const CanvasNode& node = nodes[static_cast<std::size_t>(i)];
        const retroeng::Vec2 min =
            node.position + (offset ? offset(node.id) : retroeng::Vec2{});
        const retroeng::Vec2 max = min + size(node);
        if (at.x >= min.x && at.y >= min.y && at.x <= max.x && at.y <= max.y) {
            return node.id;
        }
    }
    return std::nullopt;
}

std::optional<CanvasLink> GraphLayout::hit_link(
    const std::vector<CanvasNode>& nodes,
    const std::vector<CanvasLink>& links, const retroeng::Vec2& at,
    float zoom) {
    const std::map<int, const CanvasNode*> by_id_nodes = by_id(nodes);
    const float reach = link_reach / zoom;
    std::optional<CanvasLink> best;
    float best_distance = reach;
    for (const CanvasLink& link : links) {
        const auto from = by_id_nodes.find(link.from_node);
        const auto to = by_id_nodes.find(link.to_node);
        if (from == by_id_nodes.end() || to == by_id_nodes.end()) {
            continue;
        }
        const float d = distance(
            curve(pin(*from->second, PinSide::Out, link.from_pin),
                  pin(*to->second, PinSide::In, link.to_pin)),
            at);
        if (d <= best_distance) {
            best = link;
            best_distance = d;
        }
    }
    return best;
}

std::vector<int> GraphLayout::in_box(const std::vector<CanvasNode>& nodes,
                                     const retroeng::Vec2& a,
                                     const retroeng::Vec2& b) {
    const retroeng::Vec2 min = vec_min(a, b);
    const retroeng::Vec2 max = vec_max(a, b);
    std::vector<int> found;
    for (const CanvasNode& node : nodes) {
        const retroeng::Vec2 node_max = node.position + size(node);
        if (node.position.x <= max.x && node.position.y <= max.y &&
            node_max.x >= min.x && node_max.y >= min.y) {
            found.push_back(node.id);
        }
    }
    return found;
}

std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>> GraphLayout::bounds(
    const std::vector<CanvasNode>& nodes, const std::vector<int>* ids) {
    std::optional<std::pair<retroeng::Vec2, retroeng::Vec2>> box;
    for (const CanvasNode& node : nodes) {
        if (ids != nullptr &&
            std::find(ids->begin(), ids->end(), node.id) == ids->end()) {
            continue;
        }
        const retroeng::Vec2 max = node.position + size(node);
        box = box ? std::make_pair(vec_min(box->first, node.position),
                                   vec_max(box->second, max))
                  : std::make_pair(node.position, max);
    }
    return box;
}

retroeng::Vec2 GraphLayout::at(const GraphCurve& curve, float t) {
    const float u = 1.0f - t;
    return curve.a * (u * u * u) + curve.b * (3.0f * u * u * t) +
           curve.c * (3.0f * u * t * t) + curve.d * (t * t * t);
}

std::map<int, const CanvasNode*> GraphLayout::by_id(
    const std::vector<CanvasNode>& nodes) {
    std::map<int, const CanvasNode*> result;
    for (const CanvasNode& node : nodes) {
        result[node.id] = &node;
    }
    return result;
}

float GraphLayout::distance(const GraphCurve& curve, const retroeng::Vec2& p) {
    float best = std::numeric_limits<float>::max();
    retroeng::Vec2 prev = curve.a;
    for (int i = 1; i <= curve_steps; ++i) {
        const retroeng::Vec2 next =
            at(curve, static_cast<float>(i) / static_cast<float>(curve_steps));
        best = std::min(best, segment(prev, next, p));
        prev = next;
    }
    return best;
}

float GraphLayout::segment(const retroeng::Vec2& a, const retroeng::Vec2& b,
                           const retroeng::Vec2& p) {
    const retroeng::Vec2 ab = b - a;
    const float length = ab.length_squared();
    const float t =
        length > 0.0f
            ? std::clamp(retroeng::dot(p - a, ab) / length, 0.0f, 1.0f)
            : 0.0f;
    return retroeng::distance(p, a + ab * t);
}

}  // namespace skynet::editor
