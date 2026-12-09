#pragma once

// The FLAT look (View > Look > FLAT): the shown level's solids untextured and
// plainly shaded for blocking out a level, drawn in place of the level's own
// (Level::hide_solids) over the ORIGINAL look. Robots, sprites, the sky and
// the water stay as ORIGINAL draws them.
//
//   world mesh  light grey   faceted (FlatShade::faces)
//   movers      blue grey    at their first stage, as placed
//   ground      sand         smooth (FlatShade::smooth); an edited field is
//                            the Terrain view's (TerrainModeView)

#include <vector>

#include "retroeng/render/material.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/vertex.h"

namespace skynet {
class Level;
}

namespace skynet::editor {

class FlatLevel {
public:
    /// The meshes of `level`'s solids, made now (they go with the level's
    /// resources).
    FlatLevel(retroeng::render::Renderer& renderer, Level& level);

    FlatLevel(const FlatLevel&) = delete;
    FlatLevel& operator=(const FlatLevel&) = delete;

    /// Queues the solids; the ground unless the level hides it (an edited
    /// field drawn instead).
    void draw(const Level& level) const;

    /// The ground's material: sand, both faces (the level's ground's state).
    static retroeng::render::Material ground_material();

private:
    /// A mesh of triangles and its vertex count; none when empty.
    struct Part {
        retroeng::render::MeshHandle mesh;
        int count = 0;
    };

    Part make(std::vector<retroeng::render::Vertex> vertices);

    retroeng::render::Renderer& renderer_;
    Part world_;
    Part movers_;
    Part ground_;
};

}  // namespace skynet::editor
