#include "editor/trigger_graph_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

#include <imgui.h>

#include "editor/graph_layout.h"
#include "editor/help_tips.h"

namespace skynet::editor {

namespace {

using retroeng::Vec2;
using retroeng::Vec4;

const Vec4 background{0.09f, 0.09f, 0.1f, 1.0f};
const Vec4 grid_minor{1.0f, 1.0f, 1.0f, 0.04f};
const Vec4 grid_major_colour{1.0f, 1.0f, 1.0f, 0.09f};
const Vec4 body{0.14f, 0.14f, 0.16f, 0.96f};
const Vec4 text{0.92f, 0.92f, 0.92f, 1.0f};
const Vec4 dim{0.65f, 0.65f, 0.68f, 1.0f};
const Vec4 selected{1.0f, 0.8f, 0.2f, 1.0f};
const Vec4 edge{0.0f, 0.0f, 0.0f, 0.7f};
const Vec4 error{1.0f, 0.25f, 0.25f, 1.0f};
const Vec4 warning{1.0f, 0.65f, 0.15f, 1.0f};
const Vec4 box_fill{0.3f, 0.55f, 1.0f, 0.12f};
const Vec4 box_edge{0.3f, 0.55f, 1.0f, 0.8f};

ImU32 colour(const Vec4& c) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4{c.x, c.y, c.z, c.w});
}

ImVec4 im(const Vec4& c) { return ImVec4{c.x, c.y, c.z, c.w}; }
ImVec2 im(const Vec2& v) { return ImVec2{v.x, v.y}; }
Vec2 vec(const ImVec2& v) { return Vec2{v.x, v.y}; }

float component_min(float a, float b) { return std::min(a, b); }
float component_max(float a, float b) { return std::max(a, b); }

/// Ordinal, ASCII-case-insensitive: the filter boxes' match.
bool contains_ci(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    const auto lower = [](char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool same = true;
        for (std::size_t k = 0; k < needle.size(); ++k) {
            if (lower(haystack[i + k]) != lower(needle[k])) {
                same = false;
                break;
            }
        }
        if (same) {
            return true;
        }
    }
    return false;
}

int clamp_int(std::int64_t value) {
    return static_cast<int>(std::clamp<std::int64_t>(
        value, std::numeric_limits<int>::min(),
        std::numeric_limits<int>::max()));
}

// SetTooltip formats printf-style: the tip is passed as a value, not a format.
void tooltip(const std::string& tip) {
    ImGui::SetTooltip("%s", tip.c_str());
}

}  // namespace

TriggerGraphWindow::TriggerGraphWindow(
    std::function<GraphView*()> view,
    std::function<void(const std::string&)> log)
    : view_(std::move(view)), log_(std::move(log)), canvas_(log_) {}

void TriggerGraphWindow::focus(int node) {
    GraphView* const v = view_ ? view_() : nullptr;
    if (v != nullptr) {
        canvas_.focus(*v, node);
    }
}

void TriggerGraphWindow::begin_pick(int node, const std::string& key) {
    pick_ = std::make_pair(node, key);
}

std::optional<std::string> TriggerGraphWindow::pick(int entity) {
    if (!pick_) {
        return std::nullopt;
    }
    const std::pair<int, std::string> p = *pick_;
    pick_.reset();
    return drop(p.first, p.second, entity);
}

std::string TriggerGraphWindow::drop(int node, const std::string& key,
                                     int entity) {
    GraphView* const v = view_ ? view_() : nullptr;
    return v != nullptr ? v->set_param(node, key, entity)
                        : std::string("Trigger graph: no level");
}

std::string TriggerGraphWindow::verify() {
    GraphView* const v = view_ ? view_() : nullptr;
    if (v == nullptr) {
        return "Trigger graph: no level";
    }

    results_ = v->verify();
    const int failed = static_cast<int>(std::count_if(
        results_->begin(), results_->end(),
        [](const CanvasChain& chain) { return !chain.passed; }));
    return "Trigger graph: " + std::to_string(results_->size()) +
           " chains verified, " + std::to_string(failed) + " failed";
}

void TriggerGraphWindow::draw(bool& open) {
    const std::string name = std::string(title) + window_id;
    if (!ImGui::Begin(name.c_str(), &open,
                      ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::End();
        return;
    }

    help_tips::window(HelpPanel::Graph);
    GraphView* const v = view_ ? view_() : nullptr;
    if (v == nullptr) {
        ImGui::TextDisabled("No level shown.");
        ImGui::End();
        return;
    }

    // Esc ends a Pick while the graph has the keyboard (the level view's Esc
    // does the same there).
    if (pick_ &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        cancel_pick();
    }

    toolbar(*v);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    canvas_area(*v, ImVec2(std::max(avail.x - side_width, 64.0f), avail.y));
    ImGui::SameLine();
    side(*v);
    ImGui::End();
}

void TriggerGraphWindow::toolbar(GraphView& view) {
    if (ImGui::Button("Fit all")) {
        canvas_.frame(view, FrameScope::All);
    }
    help_tips::item(HelpPanel::Graph, "Fit all");

    ImGui::SameLine();
    if (ImGui::Button("Frame")) {
        canvas_.frame(view, FrameScope::Selection);
    }
    help_tips::item(HelpPanel::Graph, "Frame");

    ImGui::SameLine();
    bool all = canvas_.detail == NodeDetail::All;
    if (ImGui::Checkbox("All rows", &all)) {
        canvas_.detail = all ? NodeDetail::All : NodeDetail::Selected;
    }
    help_tips::item(HelpPanel::Graph, "All rows");

    ImGui::SameLine();
    if (ImGui::Button("Verify")) {
        log_(verify());
    }
    help_tips::item(HelpPanel::Graph, "Verify");

    ImGui::SameLine();
    if (pick_) {
        ImGui::TextColored(im(selected),
                           "@%d %s: click an entity in the view (Esc cancels)",
                           pick_->first, pick_->second.c_str());
        return;
    }

    ImGui::TextDisabled(
        "%.0f%%  %d nodes, %d links  (Home fit, F frame, RMB add/pan, "
        "Alt+click cuts)",
        canvas_.camera.zoom() * 100.0f,
        static_cast<int>(view.nodes().size()),
        static_cast<int>(view.links().size()));
}

// ---- the canvas ----

void TriggerGraphWindow::canvas_area(GraphView& view, const ImVec2& size) {
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse |
                                   ImGuiWindowFlags_NoMove;
    if (!ImGui::BeginChild("##graphCanvas", size, ImGuiChildFlags_Borders,
                           flags)) {
        ImGui::EndChild();
        return;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 area = ImGui::GetContentRegionAvail();
    canvas_.camera.origin = vec(origin);
    canvas_.camera.size = vec(area);
    ImDrawList* const draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin,
                        ImVec2(origin.x + area.x, origin.y + area.y),
                        colour(background));
    grid(*draw, origin, area);

    canvas_.refresh(view);
    const std::vector<CanvasNode>& nodes = canvas_.nodes();
    const std::map<int, const CanvasNode*> by_id = GraphLayout::by_id(nodes);
    std::map<int, std::vector<CanvasIssue>> issues;
    for (const CanvasIssue& issue : view.issues()) {
        issues[issue.node].push_back(issue);
    }
    links(*draw, view, by_id);
    for (const CanvasNode& n : nodes) {
        if (canvas_.selection().count(n.id) == 0) {
            node(*draw, view, n, issues[n.id], origin, area);
        }
    }
    for (const CanvasNode& n : nodes) {
        if (canvas_.selection().count(n.id) != 0) {
            node(*draw, view, n, issues[n.id], origin, area);
        }
    }

    overlay(*draw, view, by_id);
    const CanvasRequest request = canvas_.update(view, input(), vec(origin),
                                                 vec(area));
    this->request(view, request);
    add_menu(view);
    ImGui::EndChild();
}

// This frame's pointer and keys; keys only while the canvas has focus (and
// then not the level view's: Home there flies home).
CanvasInput TriggerGraphWindow::input() {
    ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered() &&
                         !ImGui::IsAnyItemHovered() &&
                         !ImGui::IsAnyItemActive();
    CanvasKeys keys = CanvasKeys::None;
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        !io.WantTextInput) {
        ImGui::SetNextFrameWantCaptureKeyboard(true);
        if (io.KeyShift) {
            keys = keys | CanvasKeys::Shift;
        }
        if (io.KeyCtrl) {
            keys = keys | CanvasKeys::Ctrl;
        }
        if (io.KeyAlt) {
            keys = keys | CanvasKeys::Alt;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            keys = keys | CanvasKeys::Delete;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false) && !io.KeyCtrl) {
            keys = keys | CanvasKeys::Frame;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
            keys = keys | CanvasKeys::FitAll;
        }
    }

    CanvasInput result;
    result.mouse = vec(io.MousePos);
    result.hovered = hovered;
    result.left_pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    result.left_down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    result.left_released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    result.left_double = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    result.right_pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    result.right_down = ImGui::IsMouseDown(ImGuiMouseButton_Right);
    result.right_released = ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    result.middle_pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Middle);
    result.middle_down = ImGui::IsMouseDown(ImGuiMouseButton_Middle);
    result.wheel = hovered ? io.MouseWheel : 0.0f;
    result.keys = keys;
    return result;
}

void TriggerGraphWindow::request(GraphView&, const CanvasRequest& request) {
    switch (request.kind) {
        case CanvasRequestKind::AddMenu:
            add_at_ = request.at;
            add_filter_.clear();
            ImGui::OpenPopup(add_popup);
            break;
        case CanvasRequestKind::Activate:
            if (activated) {
                activated(request.node);
            }
            break;
        case CanvasRequestKind::None:
            break;
    }
}

// Lines every grid_step units, every grid_major-th brighter; spread out when
// zoomed far out.
void TriggerGraphWindow::grid(ImDrawList& draw, const ImVec2& origin,
                              const ImVec2& size) {
    float step = grid_step * canvas_.camera.zoom();
    int major = grid_major;
    while (step < min_grid_pixels) {
        step *= static_cast<float>(grid_spread);
        major = std::max(major / grid_spread, 1);
    }

    const float units = step / canvas_.camera.zoom();
    const Vec2 start = canvas_.camera.to_graph(vec(origin));
    const int first = static_cast<int>(std::floor(start.x / units));
    const int first_y = static_cast<int>(std::floor(start.y / units));
    for (int i = first;; ++i) {
        const float x =
            canvas_.camera.to_screen(Vec2{static_cast<float>(i) * units, 0.0f}).x;
        if (x > origin.x + size.x) {
            break;
        }
        draw.AddLine(ImVec2{x, origin.y},
                     ImVec2{x, origin.y + size.y},
                     colour(i % major == 0 ? grid_major_colour : grid_minor));
    }

    for (int i = first_y;; ++i) {
        const float y =
            canvas_.camera.to_screen(Vec2{0.0f, static_cast<float>(i) * units}).y;
        if (y > origin.y + size.y) {
            break;
        }
        draw.AddLine(ImVec2{origin.x, y},
                     ImVec2{origin.x + size.x, y},
                     colour(i % major == 0 ? grid_major_colour : grid_minor));
    }
}

// Each link as a curve in its source node's colour; the selected one white;
// the one being dragged off left out.
void TriggerGraphWindow::links(
    ImDrawList& draw, GraphView& view,
    const std::map<int, const CanvasNode*>& by_id) {
    const float zoom = canvas_.camera.zoom();
    const std::optional<CanvasLink> detached = canvas_.detached();
    const std::optional<CanvasLink> picked_link = canvas_.selected_link();
    for (const CanvasLink& link : view.links()) {
        const auto from = by_id.find(link.from_node);
        const auto to = by_id.find(link.to_node);
        if ((detached && *detached == link) || from == by_id.end() ||
            to == by_id.end()) {
            continue;
        }

        const Vec2 a = GraphLayout::pin(*from->second, PinSide::Out,
                                        link.from_pin,
                                        canvas_.shift(from->second->id));
        const Vec2 b = GraphLayout::pin(*to->second, PinSide::In, link.to_pin,
                                        canvas_.shift(to->second->id));
        const bool picked = picked_link && *picked_link == link;
        curve(draw, a, b, picked ? text : from->second->colour,
              link_thickness * zoom * (picked ? 1.6f : 1.0f));
    }
}

void TriggerGraphWindow::curve(ImDrawList& draw, const Vec2& a, const Vec2& b,
                               const Vec4& colour_, float thickness) {
    const GraphCurve c = GraphLayout::curve(a, b);
    draw.AddBezierCubic(im(canvas_.camera.to_screen(c.a)),
                        im(canvas_.camera.to_screen(c.b)),
                        im(canvas_.camera.to_screen(c.c)),
                        im(canvas_.camera.to_screen(c.d)), colour(colour_),
                        std::max(thickness, 1.0f));
}

// The link being dragged and the selection box, over the nodes.
void TriggerGraphWindow::overlay(
    ImDrawList& draw, GraphView&,
    const std::map<int, const CanvasNode*>& by_id) {
    if (const std::optional<CanvasPin> pin = canvas_.link_source()) {
        const auto node_at = by_id.find(pin->node);
        if (node_at != by_id.end()) {
            const Vec2 at = GraphLayout::pin(*node_at->second, pin->side,
                                             pin->index);
            const Vec2 a = pin->side == PinSide::Out ? at : canvas_.pointer();
            const Vec2 b = pin->side == PinSide::Out ? canvas_.pointer() : at;
            curve(draw, a, b, text, link_thickness * canvas_.camera.zoom());
        }
    }

    if (const auto box = canvas_.box()) {
        const ImVec2 a = im(box->first);
        const ImVec2 b = im(box->second);
        const ImVec2 min{component_min(a.x, b.x), component_min(a.y, b.y)};
        const ImVec2 max{component_max(a.x, b.x), component_max(a.y, b.y)};
        draw.AddRectFilled(min, max, colour(box_fill));
        draw.AddRect(min, max, colour(box_edge));
    }
}

// ---- a node ----

void TriggerGraphWindow::node(ImDrawList& draw, GraphView& view,
                              const CanvasNode& n,
                              const std::vector<CanvasIssue>& issues,
                              const ImVec2& origin, const ImVec2& area) {
    const GraphCamera& cam = canvas_.camera;
    const float zoom = cam.zoom();
    const Vec2 shift = canvas_.shift(n.id);
    const ImVec2 min = im(cam.to_screen(n.position + shift));
    const Vec2 size = GraphLayout::size(n);
    const ImVec2 max{min.x + size.x * zoom, min.y + size.y * zoom};
    if (max.x < origin.x || max.y < origin.y || min.x > origin.x + area.x ||
        min.y > origin.y + area.y) {
        return;
    }

    const float round = rounding * zoom;
    draw.AddRectFilled(min, max, colour(body), round);
    draw.AddRectFilled(min, ImVec2{max.x, min.y + GraphLayout::header * zoom},
                       colour(n.colour * Vec4{0.6f, 0.6f, 0.6f, 1.0f}), round,
                       ImDrawFlags_RoundCornersTop);
    outline(draw, n, issues, min, max, round);

    ImGui::PushFont(ImGui::GetFont(),
                    text_height * zoom /
                        std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    draw.AddText(ImVec2{min.x + inset * zoom,
                        min.y + (GraphLayout::header - text_height) * 0.5f * zoom},
                 colour(text), n.title.c_str());
    pins(draw, view, n, shift);
    if (zoom >= min_text_zoom) {
        // Long values end at the node's edge.
        ImGui::PushClipRect(min, max, true);
        params(draw, view, n, shift);
        ImGui::PopClipRect();
    }

    ImGui::PopFont();
    if (!issues.empty() && ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(min, max)) {
        std::string text_value;
        for (const CanvasIssue& issue : issues) {
            if (!text_value.empty()) {
                text_value += "\n";
            }
            text_value +=
                issue.level == IssueLevel::Error ? "error: " : "warning: ";
            text_value += issue.text;
        }
        tooltip(text_value);
    }
}

// Red (error) or amber (warning) where validation found something, else
// yellow when selected, else a dark edge.
void TriggerGraphWindow::outline(ImDrawList& draw, const CanvasNode& n,
                                 const std::vector<CanvasIssue>& issues,
                                 const ImVec2& min, const ImVec2& max,
                                 float round) {
    const float zoom = canvas_.camera.zoom();
    if (canvas_.selection().count(n.id) != 0) {
        const float grow = issue_thickness * zoom + 1.0f;
        draw.AddRect(ImVec2{min.x - grow, min.y - grow},
                     ImVec2{max.x + grow, max.y + grow}, colour(selected), round,
                     ImDrawFlags_None,
                     select_thickness * std::max(zoom, 0.5f));
    }

    if (issues.empty()) {
        draw.AddRect(min, max, colour(edge), round);
        return;
    }

    const bool any_error =
        std::any_of(issues.begin(), issues.end(), [](const CanvasIssue& issue) {
            return issue.level == IssueLevel::Error;
        });
    draw.AddRect(min, max, colour(any_error ? error : warning), round,
                 ImDrawFlags_None,
                 issue_thickness * std::max(zoom, 0.5f));
}

// Pins as dots on the edges (filled when linked), their labels inside.
void TriggerGraphWindow::pins(ImDrawList& draw, GraphView& view,
                              const CanvasNode& n, const Vec2& shift) {
    const GraphCamera& cam = canvas_.camera;
    const float radius = GraphLayout::pin_radius * cam.zoom();
    for (int side = 0; side < 2; ++side) {
        const PinSide s = side == 0 ? PinSide::In : PinSide::Out;
        const std::vector<std::string>& labels =
            s == PinSide::In ? n.inputs : n.outputs;
        for (int k = 0; k < static_cast<int>(labels.size()); ++k) {
            const ImVec2 at = im(cam.to_screen(GraphLayout::pin(n, s, k, shift)));
            const CanvasPin pin{n.id, s, k};
            bool linked = false;
            for (const CanvasLink& link : view.links()) {
                if (link.from() == pin || link.to() == pin) {
                    linked = true;
                    break;
                }
            }
            if (linked) {
                draw.AddCircleFilled(at, radius, colour(n.colour));
            } else {
                draw.AddCircle(at, radius, colour(n.colour), 0,
                               std::max(1.5f * cam.zoom(), 1.0f));
            }

            if (cam.zoom() < min_text_zoom) {
                continue;
            }

            const float width = ImGui::CalcTextSize(labels[k].c_str()).x;
            const float x = s == PinSide::In
                                ? at.x + radius + inset * cam.zoom()
                                : at.x - radius - inset * cam.zoom() - width;
            draw.AddText(ImVec2{x, at.y - text_height * cam.zoom() * 0.5f},
                         colour(dim), labels[k].c_str());
        }
    }
}

// The parameter rows: label left, value right (a widget when near enough to
// use one).
void TriggerGraphWindow::params(ImDrawList& draw, GraphView& view,
                                const CanvasNode& n, const Vec2& shift) {
    const GraphCamera& cam = canvas_.camera;
    const float zoom = cam.zoom();
    const float label_width = GraphLayout::width * label_share * zoom;
    const float field_width =
        (GraphLayout::width - inset * 2.0f) * zoom - label_width;
    for (int i = 0; i < static_cast<int>(n.params.size()); ++i) {
        const CanvasParam& p = n.params[static_cast<std::size_t>(i)];
        const ImVec2 row = im(cam.to_screen(GraphLayout::param_row(n, i, shift)));
        const float text_y =
            row.y + (GraphLayout::row - text_height) * 0.5f * zoom;
        draw.AddText(ImVec2{row.x + inset * zoom, text_y}, colour(dim),
                     p.label.c_str());
        const ImVec2 field_at{row.x + inset * zoom + label_width, row.y};
        if (zoom < min_widget_zoom || p.kind == ParamKind::Label) {
            draw.AddText(ImVec2{field_at.x, text_y}, colour(text),
                         value_text(p).c_str());
            continue;
        }

        ImGui::PushID(n.id);
        ImGui::PushID(i);
        ImGui::PushStyleVar(
            ImGuiStyleVar_FramePadding,
            ImVec2{4.0f * zoom,
                   ((GraphLayout::row - text_height) * 0.5f - 1.0f) * zoom});
        ImGui::SetCursorScreenPos(field_at);
        ImGui::SetNextItemWidth(field_width);
        field(view, n, p);
        ImGui::PopStyleVar();
        ImGui::PopID();
        ImGui::PopID();
    }
}

std::string TriggerGraphWindow::value_text(const CanvasParam& p) {
    if (p.text) {
        return *p.text;
    }
    for (const ParamChoice& choice : p.choices) {
        if (choice.value == p.value) {
            return choice.label;
        }
    }
    return std::to_string(p.value);
}

void TriggerGraphWindow::field(GraphView& view, const CanvasNode& n,
                               const CanvasParam& p) {
    switch (p.kind) {
        case ParamKind::Number:
            number(view, n, p);
            return;
        case ParamKind::Choice:
            combo(view, n, p, &p.choices);
            return;
        case ParamKind::Entity:
            entity(view, n, p);
            return;
        case ParamKind::Label:
            return;
    }
}

// An entity field: its combo (an Outliner row of the shown level dropped on it
// sets it) and a Pick button.
void TriggerGraphWindow::entity(GraphView& view, const CanvasNode& n,
                                const CanvasParam& p) {
    const std::pair<int, std::string> id{n.id, p.key};
    const bool picking_now = pick_ && *pick_ == id;
    const char* const button = picking_now ? "Esc###pick" : "Pick###pick";
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::SetNextItemWidth(std::max(
        ImGui::CalcItemWidth() - ImGui::CalcTextSize(button, nullptr, true).x -
            style.FramePadding.x * 2.0f - style.ItemSpacing.x,
        16.0f));
    combo(view, n, p, nullptr);
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload(entity_payload)) {
            if (payload->DataSize == static_cast<int>(sizeof(int))) {
                int entity_key = 0;
                std::memcpy(&entity_key, payload->Data, sizeof(int));
                log_(drop(n.id, p.key, entity_key));
            }
        }
        ImGui::EndDragDropTarget();
    }

    ImGui::SameLine();
    if (ImGui::Button(button)) {
        pick_ = picking_now ? std::nullopt
                            : std::optional<std::pair<int, std::string>>(id);
    }

    if (ImGui::IsItemHovered()) {
        tooltip(picking_now
                    ? "Click an entity in the view; Esc cancels"
                    : "Pick in view: click an entity; or drop an Outliner row "
                      "on the field");
    }
}

// A drag (or Ctrl+click typing) that becomes one set_param when let go: one
// undo step.
void TriggerGraphWindow::number(GraphView& view, const CanvasNode& n,
                                const CanvasParam& p) {
    const std::pair<int, std::string> id{n.id, p.key};
    int value = editing_ && *editing_ == id ? edit_value_ : clamp_int(p.value);
    if (ImGui::DragInt("##n", &value, 0.2f)) {
        editing_ = id;
        edit_value_ = value;
    }

    if (ImGui::IsItemDeactivatedAfterEdit()) {
        editing_.reset();
        log_(view.set_param(n.id, p.key, value));
    }
}

// A combo of the parameter's choices, or (entity) of the view's targets with a
// filter; its list at the normal font size.
void TriggerGraphWindow::combo(GraphView& view, const CanvasNode& n,
                               const CanvasParam& p,
                               const std::vector<ParamChoice>* choices) {
    const std::string preview = value_text(p);
    if (!ImGui::BeginCombo("##c", preview.c_str(),
                           ImGuiComboFlags_HeightLarge)) {
        return;
    }

    ImGui::PushFont(ImGui::GetFont(), ImGui::GetStyle().FontSizeBase);
    std::vector<ParamChoice> targets;
    const std::vector<ParamChoice>* list = choices;
    if (list == nullptr) {
        if (ImGui::IsWindowAppearing()) {
            pick_filter_.clear();
            ImGui::SetKeyboardFocusHere();
        }

        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%s", pick_filter_.c_str());
        if (ImGui::InputTextWithHint("##pick", "filter", buffer,
                                     sizeof(buffer))) {
            pick_filter_ = buffer;
        }
        targets = view.targets(n.id, p.key);
        list = &targets;
    }

    for (const ParamChoice& choice : *list) {
        if (!pick_filter_.empty() && p.kind == ParamKind::Entity &&
            !contains_ci(choice.label, pick_filter_)) {
            continue;
        }

        if (ImGui::Selectable(choice.label.c_str(),
                              choice.value == p.value) &&
            choice.value != p.value) {
            log_(view.set_param(n.id, p.key, choice.value));
        }
    }

    ImGui::PopFont();
    ImGui::EndCombo();
}

}  // namespace skynet::editor
