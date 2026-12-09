#include "editor/graph_canvas.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

#include "editor/graph_layout.h"

namespace skynet::editor {

namespace {

bool contains(const std::vector<CanvasLink>& links, const CanvasLink& link) {
    return std::find(links.begin(), links.end(), link) != links.end();
}

}  // namespace

GraphCanvas::GraphCanvas(std::function<void(const std::string&)> log)
    : log_(std::move(log)) {}

void GraphCanvas::refresh(GraphView& view) {
    const std::vector<CanvasNode>& nodes = view.nodes();
    shown_.clear();
    if (detail == NodeDetail::All) {
        shown_ = nodes;
        return;
    }
    shown_.reserve(nodes.size());
    for (const CanvasNode& node : nodes) {
        if (static_cast<int>(node.params.size()) <= compact_rows ||
            selection_.count(node.id) != 0) {
            shown_.push_back(node);
            continue;
        }
        CanvasNode cut = node;
        cut.params.resize(static_cast<std::size_t>(compact_rows));
        shown_.push_back(std::move(cut));
    }
}

void GraphCanvas::focus(GraphView& view, int id) {
    const std::vector<CanvasNode>& nodes = view.nodes();
    if (std::find_if(nodes.begin(), nodes.end(), [id](const CanvasNode& n) {
            return n.id == id;
        }) == nodes.end()) {
        return;
    }

    select(id);
    refresh(view);
    fitted_ = true;
    if (camera.size.x <= 0.0f) {
        // Not drawn yet: centred on the first frame that knows the canvas's
        // size.
        pending_focus_ = id;
        return;
    }

    const std::map<int, const CanvasNode*> by_id = GraphLayout::by_id(shown_);
    const auto found = by_id.find(id);
    if (found == by_id.end()) {
        return;
    }
    const CanvasNode& n = *found->second;
    if (camera.zoom() < focus_zoom) {
        camera.zoom_at(camera.origin + camera.size * 0.5f,
                       focus_zoom / camera.zoom());
    }
    camera.centre_on(n.position + GraphLayout::size(n) * 0.5f);
}

void GraphCanvas::show(GraphView& view, const std::vector<int>& ids) {
    selection_.clear();
    selection_.insert(ids.begin(), ids.end());
    selected_link_.reset();
    frame(view, FrameScope::Selection);
}

void GraphCanvas::frame(GraphView& view, FrameScope scope) {
    refresh(view);
    std::vector<int> ids;
    const std::vector<int>* which = nullptr;
    if (scope == FrameScope::Selection && !selection_.empty()) {
        ids.assign(selection_.begin(), selection_.end());
        which = &ids;
    }
    if (const auto box = GraphLayout::bounds(shown_, which)) {
        fitted_ = true;
        camera.fit(box->first, box->second);
    }
}

CanvasRequest GraphCanvas::update(GraphView& view, const CanvasInput& input,
                                  const retroeng::Vec2& origin,
                                  const retroeng::Vec2& size) {
    camera.origin = origin;
    camera.size = size;
    prune(view);
    refresh(view);
    if (pending_focus_) {
        const int focus_id = *pending_focus_;
        if (size.x > 0.0f) {
            pending_focus_.reset();
            focus(view, focus_id);
        }
    }

    if (!fitted_ && size.x > 0.0f && !view.nodes().empty()) {
        fitted_ = true;
        frame(view, FrameScope::All);
    }

    CanvasRequest request = pan(input);
    if (input.hovered && input.wheel != 0.0f) {
        camera.zoom_at(input.mouse, std::pow(wheel_step, input.wheel));
    }

    if (input.left_pressed && input.hovered && mode_ == Mode::Idle) {
        press(view, input);
    }

    if (mode_ == Mode::Moving && dragged(input.mouse)) {
        move_delta_ = camera.to_graph(input.mouse) - press_graph_;
    }

    if (input.left_released || (!input.left_down && mode_ != Mode::Idle)) {
        release(view, input);
    }

    if (input.left_double && input.hovered) {
        if (const auto hit =
                GraphLayout::hit_node(shown_, camera.to_graph(input.mouse))) {
            request.kind = CanvasRequestKind::Activate;
            request.node = *hit;
        }
    }

    keys(view, input.keys);
    last_mouse_ = input.mouse;
    refresh(view);
    return request;
}

CanvasRequest GraphCanvas::pan(const CanvasInput& input) {
    if ((input.right_pressed || input.middle_pressed) && input.hovered) {
        // Panning counts from the press point (the pointer may have jumped
        // since the last frame).
        panning_ = true;
        pan_moved_ = false;
        press_screen_ = input.mouse;
        last_mouse_ = input.mouse;
    }

    if (panning_ && (input.right_down || input.middle_down)) {
        camera.pan(input.mouse - last_mouse_);
        pan_moved_ = pan_moved_ || dragged(input.mouse);
    }

    if (!panning_ || input.right_down || input.middle_down) {
        return CanvasRequest{};
    }

    panning_ = false;
    if (input.right_released && !pan_moved_) {
        CanvasRequest request;
        request.kind = CanvasRequestKind::AddMenu;
        request.at = camera.to_graph(press_screen_);
        return request;
    }
    return CanvasRequest{};
}

void GraphCanvas::press(GraphView& view, const CanvasInput& input) {
    press_screen_ = input.mouse;
    press_graph_ = camera.to_graph(input.mouse);
    move_delta_ = retroeng::Vec2{};

    // A pin: drag a new link from it, or an input pin's link off it.
    if (const auto pin = GraphLayout::hit_pin(shown_, press_graph_, camera.zoom())) {
        mode_ = Mode::Linking;
        link_from_ = *pin;
        detached_.reset();
        if (pin->side == PinSide::In) {
            if (const auto link = last_into(view, *pin)) {
                link_from_ = link->from();
                detached_ = link;
            }
        }
        return;
    }

    if (const auto id = GraphLayout::hit_node(shown_, press_graph_)) {
        press_node(*id, input.keys);
        return;
    }

    if (const auto hit =
            GraphLayout::hit_link(shown_, view.links(), press_graph_,
                                  camera.zoom())) {
        press_link(view, *hit, input.keys);
        return;
    }

    mode_ = Mode::Boxing;
}

void GraphCanvas::press_node(int id, CanvasKeys keys) {
    selected_link_.reset();
    if (has(keys, CanvasKeys::Ctrl)) {
        if (selection_.erase(id) == 0) {
            selection_.insert(id);
        }
        return;
    }

    if (selection_.count(id) == 0) {
        if (!has(keys, CanvasKeys::Shift)) {
            selection_.clear();
        }
        selection_.insert(id);
    }

    mode_ = Mode::Moving;
}

void GraphCanvas::press_link(GraphView& view, const CanvasLink& link,
                             CanvasKeys keys) {
    selection_.clear();
    if (has(keys, CanvasKeys::Alt)) {
        log(view.disconnect(link));
        selected_link_.reset();
        return;
    }

    selected_link_ = link;
}

void GraphCanvas::release(GraphView& view, const CanvasInput& input) {
    const Mode mode = mode_;
    mode_ = Mode::Idle;
    switch (mode) {
        case Mode::Moving:
            end_move(view);
            break;
        case Mode::Linking:
            end_link(view, input.mouse);
            break;
        case Mode::Boxing:
            end_box(view, input);
            break;
        case Mode::Idle:
            break;
    }
}

void GraphCanvas::end_move(GraphView& view) {
    const retroeng::Vec2 delta = move_delta_;
    move_delta_ = retroeng::Vec2{};
    if ((delta.x == 0.0f && delta.y == 0.0f) || selection_.empty()) {
        return;
    }

    log(view.move(ordered(view), delta));
}

void GraphCanvas::end_link(GraphView& view, const retroeng::Vec2& mouse) {
    const auto target = GraphLayout::hit_pin(shown_, camera.to_graph(mouse),
                                             camera.zoom());
    const bool valid = target && target->side != link_from_.side &&
                       target->node != link_from_.node;
    const std::optional<CanvasLink> link =
        valid ? std::optional<CanvasLink>(CanvasLink::between(link_from_, *target))
              : std::nullopt;

    if (detached_) {
        const CanvasLink old = *detached_;
        detached_.reset();
        if (link == old) {
            return;
        }

        // Dropped on another pin: moved in one edit; elsewhere: removed.
        if (link && !contains(view.links(), *link)) {
            log(view.relink(old, *link));
        } else {
            log(view.disconnect(old));
        }
        return;
    }

    if (link && !contains(view.links(), *link)) {
        log(view.connect(*link));
    }
}

void GraphCanvas::end_box(GraphView& view, const CanvasInput& input) {
    (void)view;
    const bool additive = has(input.keys, CanvasKeys::Shift);
    selected_link_.reset();
    if (!additive) {
        selection_.clear();
    }

    if (!dragged(input.mouse)) {
        return;
    }

    const std::vector<int> found =
        GraphLayout::in_box(shown_, press_graph_, camera.to_graph(input.mouse));
    selection_.insert(found.begin(), found.end());
}

void GraphCanvas::keys(GraphView& view, CanvasKeys keys) {
    if (has(keys, CanvasKeys::Delete) && mode_ == Mode::Idle) {
        delete_selected(view);
    }

    if (has(keys, CanvasKeys::Frame)) {
        frame(view, FrameScope::Selection);
    }

    if (has(keys, CanvasKeys::FitAll)) {
        frame(view, FrameScope::All);
    }
}

void GraphCanvas::delete_selected(GraphView& view) {
    if (!selection_.empty()) {
        log(view.remove(ordered(view)));
        selection_.clear();
        return;
    }

    if (selected_link_) {
        log(view.disconnect(*selected_link_));
        selected_link_.reset();
    }
}

void GraphCanvas::select(int id) {
    selection_.clear();
    selection_.insert(id);
    selected_link_.reset();
}

void GraphCanvas::prune(GraphView& view) {
    if (!selection_.empty()) {
        std::set<int> present;
        for (const CanvasNode& node : view.nodes()) {
            present.insert(node.id);
        }
        for (auto it = selection_.begin(); it != selection_.end();) {
            it = present.count(*it) != 0 ? std::next(it) : selection_.erase(it);
        }
    }

    if (selected_link_ && !contains(view.links(), *selected_link_)) {
        selected_link_.reset();
    }
}

std::vector<int> GraphCanvas::ordered(GraphView& view) const {
    std::vector<int> ids;
    for (const CanvasNode& node : view.nodes()) {
        if (selection_.count(node.id) != 0) {
            ids.push_back(node.id);
        }
    }
    return ids;
}

std::optional<CanvasLink> GraphCanvas::last_into(GraphView& view,
                                                 const CanvasPin& pin) {
    std::optional<CanvasLink> last;
    for (const CanvasLink& link : view.links()) {
        if (link.to() == pin) {
            last = link;
        }
    }
    return last;
}

}  // namespace skynet::editor
