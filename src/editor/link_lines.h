#pragma once

// The trigger links of the shown level drawn as arrows between its records
// (View > Link lines), coloured by the act family of the record they leave; the
// selected record's chain once more in white.

#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/vertex.h"
#include "editor/editor_world.h"

namespace skynet::editor {

class EditorSession;
class EditorWindow;
class Selection;
class ShownLevel;
struct ViewChoices;

class LinkLines {
public:
    LinkLines(EditorSession& session, ShownLevel& shown, Selection& selection,
              EditorWindow& window, const ViewChoices& view);

    /// The shown level's links as arrows, coloured by the act family of the
    /// record they leave; the selected record's chain once more in white.
    void draw();

    /// Before the level's mark: a re-bake releases what is made after it.
    void make();
    /// The lines are made again.
    void invalidate() { links_stale_ = true; }

private:
    struct LinkRange {
        int start = 0;
        int count = 0;
        retroeng::Vec4 colour;
    };

    void build();
    void add_range(const retroeng::Vec4& colour);
    retroeng::Vec3 centre(int key);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorWindow& window_;
    const ViewChoices& view_;
    retroeng::render::MeshHandle link_lines_;
    std::vector<retroeng::Vec3> link_points_;
    std::vector<retroeng::render::Vertex> link_vertices_;
    std::vector<LinkRange> link_ranges_;
    /// The links are built again (the selection or the document changed).
    std::optional<OutlinerItem> links_of_;
    /// The links' and markers' lines and the gizmos are made again.
    bool links_stale_ = true;
};

}  // namespace skynet::editor
