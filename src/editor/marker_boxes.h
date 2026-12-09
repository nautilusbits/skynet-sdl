#pragma once

// The markers' and lights' boxes drawn in the view (View > Markers, Lights).

#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/vertex.h"

namespace skynet::editor {

class EditorWindow;
class ShownLevel;
struct ViewChoices;

class MarkerBoxes {
public:
    MarkerBoxes(ShownLevel& shown, EditorWindow& window,
                const ViewChoices& view);

    /// The markers' and lights' boxes as line vertices (the gizmo meshes).
    void draw();

    /// Before the level's mark: a re-bake releases what is made after it.
    void make();
    /// The boxes are made again.
    void invalidate() { gizmos_stale_ = true; }

private:
    ShownLevel& shown_;
    EditorWindow& window_;
    const ViewChoices& view_;
    retroeng::render::MeshHandle marker_gizmos_;
    retroeng::render::MeshHandle light_gizmos_;
    /// The markers'/lights' line vertices now in their meshes.
    int marker_vertex_count_ = 0;
    int light_vertex_count_ = 0;
    std::vector<retroeng::render::Vertex> gizmo_vertices_;
    bool gizmos_stale_ = true;
};

}  // namespace skynet::editor
