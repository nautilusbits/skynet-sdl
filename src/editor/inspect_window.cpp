#include "editor/inspect_window.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>

#include "editor/editor_prefs.h"
#include "editor/inspect_model.h"

namespace skynet::editor {

namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;

/// The overlay's spacing from the view's edge (the preview line's).
constexpr float margin = 8.0f;
/// The same window background as the preview's line.
constexpr float overlay_alpha = 0.6f;
/// The window while the look has the mouse: seen through, not clickable.
constexpr float resting_alpha = 0.45f;
/// A label's gap over its point and its box padding (pixels).
constexpr float label_gap = 6.0f;
constexpr float label_pad = 3.0f;
/// A trigger's chain line (pixels).
constexpr float link_width = 1.5f;
/// The arrowhead at each record the chain starts: its length and half its
/// width (pixels).
constexpr float arrow_length = 9.0f;
constexpr float arrow_half_width = 4.0f;
/// A line is cut this far in front of the eye (clip w): past it the
/// division flips the far end.
constexpr float near_w = 1.0e-3f;

const ImU32 robot_colour = IM_COL32(255, 230, 120, 255);
const ImU32 dead_colour = IM_COL32(160, 160, 160, 255);
const ImU32 objective_colour = IM_COL32(120, 220, 255, 255);
const ImU32 destructible_colour = IM_COL32(255, 150, 110, 255);
const ImU32 trigger_colour = IM_COL32(140, 255, 140, 255);
const ImU32 box_colour = IM_COL32(0, 0, 0, 150);

ImU32 colour_of(const InspectLabel& label) {
    if (label.tone != LabelTone::Live) {
        return dead_colour;
    }
    switch (label.kind) {
        case LabelKind::Objective:
            return objective_colour;
        case LabelKind::Destructible:
            return destructible_colour;
        case LabelKind::Trigger:
            return trigger_colour;
        case LabelKind::Robot:
            break;
    }
    return robot_colour;
}

/// A clip-space point (w > 0) on a `size` screen at `origin`.
Vec2 to_screen(const Vec4& clip, const Vec2& origin, const Vec2& size) {
    const Vec2 ndc{clip.x / clip.w, clip.y / clip.w};
    return Vec2{origin.x + (ndc.x * 0.5f + 0.5f) * size.x,
                origin.y + (0.5f - ndc.y * 0.5f) * size.y};
}

/// The window's last line: how to reach it.
const char* hint(InspectMode mode, bool resting) {
    if (mode == InspectMode::Editing) {
        return "Shown in Preview (F5); F8 there frees the cursor";
    }
    if (mode == InspectMode::Console) {
        return "Esc closes the console";
    }
    return resting ? "F8 frees the cursor" : "F8: back to the look";
}

/// A checkbox for one of the model's toggles.
void toggle(InspectModel& model, const char* text, InspectPart part) {
    bool on = model.on(part);
    if (ImGui::Checkbox(text, &on)) {
        model.set(part, on ? Toggle::On : Toggle::Off);
    }
}

}  // namespace

InspectWindow::InspectWindow(InspectModel& model) : model_(model) {}

void InspectWindow::keys() {
    if (!ImGui::IsKeyPressed(ImGuiKey_F8, false)) {
        return;
    }

    if (!model_.on(InspectPart::Window)) {
        model_.set(InspectPart::Window, Toggle::On);
        model_.set_interactive(Toggle::On);
        return;
    }
    model_.set_interactive(model_.interactive() ? Toggle::Off : Toggle::On);
}

void InspectWindow::draw(InspectMode mode) {
    if (!model_.on(InspectPart::Window)) {
        return;
    }

    // Over a preview the window rests (seen through, no clicks) until F8
    // frees the cursor.
    const bool resting = mode == InspectMode::Preview && !model_.interactive();
    ImGuiWindowFlags flags =
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking;
    if (resting) {
        flags |= ImGuiWindowFlags_NoInputs;
        ImGui::SetNextWindowBgAlpha(resting_alpha);
    }
    if (mode != InspectMode::Editing) {
        ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    }
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(main->Pos.x + main->Size.x * 0.7f, main->Pos.y + 4.0f * margin),
        ImGuiCond_FirstUseEver);

    bool open = true;
    if (ImGui::Begin("Inspect", &open, flags)) {
        toggle(model_, "Info lines", InspectPart::Info);
        toggle(model_, "Robot labels", InspectPart::Robots);
        // Dead robots belong to the robot labels: under them, idle without.
        ImGui::Indent();
        ImGui::BeginDisabled(!model_.on(InspectPart::Robots));
        toggle(model_, "Dead robots", InspectPart::Dead);
        ImGui::EndDisabled();
        ImGui::Unindent();
        toggle(model_, "Destructibles", InspectPart::Destructibles);
        toggle(model_, "Triggers", InspectPart::Triggers);

        float distance = model_.distance();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::SliderFloat("Distance", &distance,
                               EditorPrefs::min_inspect_distance,
                               EditorPrefs::max_inspect_distance, "%.0f u",
                               ImGuiSliderFlags_Logarithmic)) {
            model_.set_distance(distance);
        }

        ImGui::TextDisabled("%s", hint(mode, resting));
    }
    ImGui::End();

    if (!open) {
        model_.set(InspectPart::Window, Toggle::Off);
    }
}

void InspectWindow::draw_overlay(const retroeng::Mat4& view_projection,
                                 float top) {
    draw_links(view_projection);
    draw_labels(view_projection);
    draw_info(top);
}

std::optional<Vec2> InspectWindow::project(const Vec3& at,
                                           const retroeng::Mat4& view_projection,
                                           const Vec2& origin,
                                           const Vec2& size) {
    const Vec4 clip =
        retroeng::transform(Vec4{at.x, at.y, at.z, 1.0f}, view_projection);
    if (clip.w <= 0.0f) {
        return std::nullopt;
    }
    return to_screen(clip, origin, size);
}

std::optional<std::pair<Vec2, Vec2>> InspectWindow::segment(
    const Vec3& a, const Vec3& b, const retroeng::Mat4& view_projection,
    const Vec2& origin, const Vec2& size) {
    Vec4 from = retroeng::transform(Vec4{a, 1.0f}, view_projection);
    Vec4 to = retroeng::transform(Vec4{b, 1.0f}, view_projection);
    if (from.w < near_w && to.w < near_w) {
        return std::nullopt;
    }

    // The end behind the eye moved along the line to just in front of it.
    if (from.w < near_w) {
        from = from + (to - from) * ((near_w - from.w) / (to.w - from.w));
    } else if (to.w < near_w) {
        to = to + (from - to) * ((near_w - to.w) / (from.w - to.w));
    }
    return std::make_pair(to_screen(from, origin, size),
                          to_screen(to, origin, size));
}

std::optional<std::array<Vec2, 3>> InspectWindow::arrowhead(const Vec2& from,
                                                            const Vec2& to) {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < arrow_length) {
        return std::nullopt;
    }

    // Its tip at `to`, its back `arrow_length` along the line toward `from`.
    const Vec2 along{dx / length, dy / length};
    const Vec2 back{to.x - along.x * arrow_length,
                    to.y - along.y * arrow_length};
    const Vec2 side{-along.y * arrow_half_width, along.x * arrow_half_width};
    return std::array<Vec2, 3>{to, Vec2{back.x + side.x, back.y + side.y},
                               Vec2{back.x - side.x, back.y - side.y}};
}

void InspectWindow::draw_info(float top) {
    const std::vector<std::string>& lines = model_.info();
    if (lines.empty()) {
        return;
    }

    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x + margin, main->Pos.y + top));
    ImGui::SetNextWindowViewport(main->ID);
    ImGui::SetNextWindowBgAlpha(overlay_alpha);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("##inspect_info", nullptr, flags)) {
        for (const std::string& line : lines) {
            ImGui::TextUnformatted(line.c_str());
        }
    }
    ImGui::End();
}

void InspectWindow::draw_links(const retroeng::Mat4& view_projection) {
    // Under the labels: a trigger's chain from it through what it starts.
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImDrawList* list = ImGui::GetBackgroundDrawList(
        const_cast<ImGuiViewport*>(main));
    const Vec2 origin{main->Pos.x, main->Pos.y};
    const Vec2 size{main->Size.x, main->Size.y};
    for (const InspectLabel& label : model_.labels()) {
        const ImU32 colour = colour_of(label);
        Vec3 from = label.at;
        for (const Vec3& to : label.links) {
            const auto line = segment(from, to, view_projection, origin, size);
            from = to;
            if (!line) {
                continue;
            }
            list->AddLine(ImVec2(line->first.x, line->first.y),
                          ImVec2(line->second.x, line->second.y), colour,
                          link_width);

            // The arrowhead where a record is started; none at a cut end.
            if (!project(to, view_projection, origin, size)) {
                continue;
            }
            const std::optional<std::array<Vec2, 3>> head =
                arrowhead(line->first, line->second);
            if (head) {
                list->AddTriangleFilled(ImVec2((*head)[0].x, (*head)[0].y),
                                        ImVec2((*head)[1].x, (*head)[1].y),
                                        ImVec2((*head)[2].x, (*head)[2].y),
                                        colour);
            }
        }
    }
}

void InspectWindow::draw_labels(const retroeng::Mat4& view_projection) {
    // Far ones first: the near labels are drawn over them.
    std::vector<const InspectLabel*> order;
    for (const InspectLabel& label : model_.labels()) {
        order.push_back(&label);
    }
    std::sort(order.begin(), order.end(),
              [](const InspectLabel* a, const InspectLabel* b) {
                  return a->distance > b->distance;
              });

    // Under the ImGui windows, over the view.
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImDrawList* list = ImGui::GetBackgroundDrawList(
        const_cast<ImGuiViewport*>(main));
    const Vec2 origin{main->Pos.x, main->Pos.y};
    const Vec2 size{main->Size.x, main->Size.y};
    const float line_height = ImGui::GetTextLineHeight();
    for (const InspectLabel* label : order) {
        const std::optional<Vec2> at =
            project(label->at, view_projection, origin, size);
        if (!at || at->x < origin.x || at->x > origin.x + size.x ||
            at->y < origin.y || at->y > origin.y + size.y) {
            continue;
        }

        // The box centred over the point, its lines top down.
        float width = 0.0f;
        for (const std::string& line : label->lines) {
            width = std::max(width, ImGui::CalcTextSize(line.c_str()).x);
        }
        const float height =
            line_height * static_cast<float>(label->lines.size());
        const ImVec2 corner(std::floor(at->x - width * 0.5f),
                            std::floor(at->y - height - label_gap));
        list->AddRectFilled(
            ImVec2(corner.x - label_pad, corner.y - label_pad),
            ImVec2(corner.x + width + label_pad, corner.y + height + label_pad),
            box_colour);
        const ImU32 colour = colour_of(*label);
        for (std::size_t i = 0; i < label->lines.size(); ++i) {
            list->AddText(
                ImVec2(corner.x,
                       corner.y + line_height * static_cast<float>(i)),
                colour, label->lines[i].c_str());
        }
        list->AddCircleFilled(ImVec2(at->x, at->y), 2.5f, colour);
    }
}

}  // namespace skynet::editor
