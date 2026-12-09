#pragma once

// Port of SkyNet.Game/Net/DmNavLines.cs: the console's `navmesh on` view — the
// bots' (or the campaign walkers', RobotNav's) nav mesh as polygon outlines and
// each one's path ahead as a line from its feet through its corners, drawn over
// the level unfogged (navigation::NavLines makes them). The outlines are built once per mesh and uploaded once;
// the paths every frame.

#include <cstddef>
#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/vertex.h"

namespace retroeng::render {
class Renderer;
}  // namespace retroeng::render

namespace skynet::actors {

class DmNavLines {
public:
    explicit DmNavLines(retroeng::render::Renderer& renderer);
    ~DmNavLines();

    DmNavLines(const DmNavLines&) = delete;
    DmNavLines& operator=(const DmNavLines&) = delete;

    /// Queues `outline` and `paths`; nothing without an outline.
    void draw(const std::vector<retroeng::render::Vertex>& outline,
              const std::vector<retroeng::render::Vertex>& paths);

private:
    retroeng::render::Renderer* renderer_ = nullptr;
    retroeng::render::MeshHandle mesh_;
    retroeng::render::MeshHandle paths_mesh_;
    /// The outline uploaded (its bytes' address, as C#'s marker).
    const void* uploaded_ = nullptr;
    std::size_t uploaded_count_ = 0;
    std::size_t paths_count_ = 0;
};

}  // namespace skynet::actors
