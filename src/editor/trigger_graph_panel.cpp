#include "editor/trigger_graph_panel.h"

#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "editor/edit_document.h"
#include "editor/editor_camera.h"
#include "editor/editor_session.h"
#include "editor/mission_opener.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/trigger_graph.h"
#include "editor/trigger_graph_verify.h"
#include "editor/trigger_graph_view.h"
#include "editor/trigger_graph_window.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

// A node added from the menu stands this far before the camera (world units).
constexpr float new_node_distance = 256.0f;
constexpr float graph_width = 1100.0f;

/// "@0773f": a record key in the verifier's spelling.
std::string at_key(int key) {
    std::ostringstream out;
    out << '@' << std::hex << std::setfill('0') << std::setw(5) << key;
    return out.str();
}

}  // namespace

TriggerGraphPanel::TriggerGraphPanel(EditorSession& session, ShownLevel& shown,
                                     Selection& selection, EditorCamera& camera,
                                     MissionOpener& opener)
    : session_(session),
      shown_(shown),
      selection_(selection),
      camera_(camera),
      opener_(opener) {}

// A field's Pick (Trigger graph) takes the level view's click: the field set,
// the selection stays.
bool TriggerGraphPanel::pick(int entity) {
    if (!graph_window_ || !graph_window_->picking()) {
        return false;
    }

    retroeng::Log::info("Edit", graph_window_->pick(entity).value_or(""));
    return true;
}

// An Outliner row of the shown level drags onto a Trigger graph entity field
// (its key the payload).
void TriggerGraphPanel::drag_source(const std::string& instance,
                                    const formats::MapFile& map,
                                    const formats::MapEntity& entity) {
    if (!shown_.instance() || instance != *shown_.instance() || !show_graph_ ||
        !ImGui::BeginDragDropSource()) {
        return;
    }

    const int key = entity.file_offset;
    ImGui::SetDragDropPayload(TriggerGraphWindow::entity_payload, &key,
                              sizeof(int), ImGuiCond_None);
    ImGui::TextUnformatted(EditorWorld::label(map, entity).c_str());
    ImGui::TextDisabled("Drop on a Trigger graph field");
    ImGui::EndDragDropSource();
}

void TriggerGraphPanel::frame(const retroeng::Vec2& at, float width,
                              float height) {
    if (!show_graph_) {
        return;
    }
    ensure_window();

    // The level view's selection focuses its node (once per change).
    if (selection_.primary() && !selection_.primary()->is_instance() &&
        (!graph_focused_ || *selection_.primary() != *graph_focused_) &&
        shown_.instance() &&
        selection_.primary()->instance == *shown_.instance()) {
        graph_focused_ = selection_.primary();
        graph_window_->focus(selection_.primary()->entity);
    }

    // First shown over the view's free part, widened to graph_width (leftwards
    // when the screen ends).
    ImGuiViewport* const main = ImGui::GetMainViewport();
    const float w = std::min(std::max(width, graph_width), main->Size.x);
    const float x = std::max(std::min(at.x, main->Size.x - w), 0.0f);
    ImGui::SetNextWindowPos(ImVec2{main->Pos.x + x, main->Pos.y + at.y},
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2{w, height}, ImGuiCond_FirstUseEver);
    graph_window_->draw(show_graph_);
}

void TriggerGraphPanel::ensure_window() {
    if (graph_window_) {
        return;
    }

    graph_window_ = std::make_shared<TriggerGraphWindow>(
        [this]() -> GraphView* { return view(); },
        [](const std::string& line) { retroeng::Log::info("Edit", line); });
    graph_window_->activated = [this](int key) {
        if (!shown_.instance()) {
            return;
        }

        const OutlinerItem item{*shown_.instance(), key};
        graph_focused_ = item;
        selection_.select(item);
        opener_.fly_to(item);
    };
}

// The shown level's graph; a new view when the document or the shown layer
// changed.
GraphView* TriggerGraphPanel::view() {
    const std::optional<std::string> layer = shown_.layer();
    if (session_.doc() == nullptr || !layer) {
        graph_view_.reset();
        graph_doc_ = nullptr;
        return nullptr;
    }

    if (graph_view_ && graph_doc_ == session_.doc() &&
        graph_view_->layer() == *layer) {
        return graph_view_.get();
    }

    graph_view_.reset();
    EditDocument* const doc = session_.doc();
    const std::string layer_name = *layer;
    graph_view_ = std::make_shared<TriggerGraphView>(
        *doc, layer_name,
        [this] { return camera_.eye + camera_.forward() * new_node_distance; },
        [this, doc, layer_name](const TriggerGraph&) {
            const std::vector<ChainVerdict> verdicts =
                GraphVerify::all(*doc, layer_name, session_.transfrm());
            std::vector<CanvasChain> rows;
            rows.reserve(verdicts.size());
            for (const ChainVerdict& verdict : verdicts) {
                rows.push_back(verdict_row(verdict));
            }
            // Failed chains first (a stable order, as OrderBy).
            std::stable_sort(rows.begin(), rows.end(),
                             [](const CanvasChain& a, const CanvasChain& b) {
                                 return !a.passed && b.passed;
                             });
            return rows;
        });
    graph_doc_ = doc;
    return graph_view_.get();
}

// A chain's verdict as a Verify row (failed ones first): it fails when a start
// does nothing, fails the mission or misses a record; each problem a row on
// its node.
CanvasChain TriggerGraphPanel::verdict_row(const ChainVerdict& verdict) {
    std::string text;
    if (verdict.runs.empty()) {
        text = verdict.what;
    } else {
        for (std::size_t i = 0; i < verdict.runs.size(); ++i) {
            if (i != 0) {
                text += '\n';
            }
            text += verdict.runs[i].summary();
        }
    }

    std::vector<CanvasIssue> problems;
    for (const auto& problem : verdict.problems()) {
        problems.push_back(
            CanvasIssue{problem.first, IssueLevel::Error, problem.second});
    }
    return CanvasChain{verdict.what + " " + at_key(verdict.head),
                       verdict.passed(), text, verdict.keys,
                       std::move(problems)};
}

void TriggerGraphPanel::show_selected() {
    // frame() focuses the selection's node once graph_focused_ differs.
    show_graph_ = true;
    graph_focused_.reset();
}

void TriggerGraphPanel::forget_document() {
    graph_view_.reset();
    graph_doc_ = nullptr;
}

}  // namespace skynet::editor
