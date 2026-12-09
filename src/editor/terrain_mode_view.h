#pragma once

// Port of SkyNet.Edit/TerrainModeView.cs: the edited terrain in the viewport.
// Until the first change the level's own ground draws; from then on the
// level's ground is hidden and this draws the model's field as one dynamic
// mesh per chunk, rebuilt only where take_dirty() says. Same atlas and
// material as the level's ground, so ORIGINAL and ENHANCED look as the game
// draws them. Also the brush ring. The meshes are made after the level's scope
// mark: showing another level releases them.
//
// The C# view reads the level's ground (Level.Ground); the C++ Level keeps it
// private, so the ground is passed in (null: the mesh is not drawn).

#include <cstdint>
#include <unordered_set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/culling.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/vertex.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_edit.h"
#include "editor/surfaces.h"
#include "editor/terrain_mode.h"
#include "world/terrain.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet {
class Level;
}

namespace skynet::editor {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Bounds;
using retroeng::render::MeshHandle;
using retroeng::render::Vertex;

class TerrainModeView {
public:
    static constexpr int ring_segments = 64;
    /// Above the ground so the ring is not lost in it.
    static constexpr float ring_lift = 6.0f;

    /// `ground`: the level's own ground (its material and atlas), or null.
    /// `surfaces` Flat: the field drawn as the FLAT look's ground (FlatLevel).
    TerrainModeView(retroeng::render::Renderer& renderer, Level& level,
                    TerrainModel& model,
                    const Terrain* ground = nullptr,
                    Surfaces surfaces = Surfaces::Textured);

    Level& level() { return *level_; }
    const Level& level() const { return *level_; }

    TerrainModel& model() { return *model_; }
    const TerrainModel& model() const { return *model_; }

    /// True once the field differs from the level's baked ground (it then
    /// draws instead).
    bool active() const { return active_; }

    /// Chunks rebuilt by the last update() (the status bar shows it).
    int rebuilt() const { return rebuilt_; }

    /// The cells the last update() took from the model (the collision field
    /// follows them).
    const std::vector<GridRect>& changed() const { return changed_; }

    /// The field drawn from the model from now on, the level's ground off (a
    /// model edited before this level was built: its baked ground is stale).
    void activate();

    /// The model's changes into the chunk meshes: only the chunks they touch.
    void update();

    void draw();

    /// The brush ring at `hit`: the radius, and where the falloff's weight is
    /// half.
    void draw_ring(const Vec3& hit, float radius, BrushFalloff falloff);

private:
    /// A circle draped on the ground, as line pairs.
    void circle(const Vec3& centre, float radius);

    /// One chunk's mesh from the model, as the game's Terrain builds its
    /// ground.
    void build(int chunk);

    retroeng::render::Renderer* renderer_ = nullptr;
    Level* level_ = nullptr;
    TerrainModel* model_ = nullptr;
    const Terrain* ground_ = nullptr;
    Surfaces surfaces_ = Surfaces::Textured;
    AtlasLayout layout_;
    std::vector<MeshHandle> chunks_;
    std::vector<Bounds> bounds_;
    std::vector<int> counts_;
    std::unordered_set<int> dirty_;
    MeshHandle ring_;
    std::vector<Vertex> ring_vertices_;
    int outer_count_ = 0;
    bool active_ = false;
    int rebuilt_ = 0;
    std::vector<GridRect> changed_;
};

}  // namespace skynet::editor
