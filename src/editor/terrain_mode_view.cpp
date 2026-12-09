#include "editor/terrain_mode_view.h"

#include <cmath>
#include <cstddef>
#include <vector>

#include "retroeng/editor/selection_outline.h"
#include "retroeng/render/material.h"
#include "retroeng/render/renderer.h"
#include "editor/flat_level.h"
#include "editor/flat_shade.h"
#include "editor/terrain_mode_brush.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

using retroeng::Vec4;

constexpr float tau = 6.28318530717958647692f;
const Vec2 no_uv{};
const Vec4 outer_colour{1.0f, 0.85f, 0.2f, 1.0f};
const Vec4 inner_colour{1.0f, 1.0f, 1.0f, 0.6f};

}  // namespace

TerrainModeView::TerrainModeView(retroeng::render::Renderer& renderer,
                                 Level& level, TerrainModel& model,
                                 const Terrain* ground, Surfaces surfaces)
    : renderer_(&renderer),
      level_(&level),
      model_(&model),
      ground_(ground),
      surfaces_(surfaces),
      layout_(Terrain::layout(
          level.textures().bank(Terrain::tile_bank))) {
    const int across = BrushMath::chunks_across(model.corners());
    chunks_.resize(static_cast<std::size_t>(across) *
                   static_cast<std::size_t>(across));
    bounds_.resize(chunks_.size());
    counts_.resize(chunks_.size());
    ring_ = renderer.create_dynamic_mesh(ring_segments * 4);
}

void TerrainModeView::activate() {
    if (active_) {
        return;
    }

    active_ = true;
    level_->hide_ground = true;
    for (std::size_t i = 0; i < chunks_.size(); ++i) {
        dirty_.insert(static_cast<int>(i));
    }
}

void TerrainModeView::update() {
    changed_ = model_->take_dirty();
    for (const GridRect& rect : changed_) {
        activate();
        for (const int chunk : BrushMath::chunks(rect, model_->corners())) {
            dirty_.insert(chunk);
        }
    }

    rebuilt_ = static_cast<int>(dirty_.size());
    for (const int chunk : dirty_) {
        build(chunk);
    }

    dirty_.clear();
}

void TerrainModeView::draw() {
    if (!active_ || ground_ == nullptr) {
        return;
    }

    const retroeng::render::Material material =
        surfaces_ == Surfaces::Flat ? FlatLevel::ground_material()
                                    : ground_->material();
    for (std::size_t i = 0; i < chunks_.size(); ++i) {
        if (counts_[i] > 0) {
            renderer_->draw(chunks_[i], 0, counts_[i], material, 0,
                            retroeng::Mat4::identity(), bounds_[i]);
        }
    }
}

void TerrainModeView::draw_ring(const Vec3& hit, float radius,
                                BrushFalloff falloff) {
    ring_vertices_.clear();
    circle(hit, radius);
    outer_count_ = static_cast<int>(ring_vertices_.size());
    circle(hit, BrushMath::half_weight(radius, falloff));
    ring_vertices_.push_back(Vertex{hit, no_uv, 0xFFFFFFFFu});
    ring_vertices_.push_back(Vertex{
        hit + Vec3{0.0f, radius * 0.25f, 0.0f}, no_uv, 0xFFFFFFFFu});
    renderer_->update_mesh(ring_, ring_vertices_.data(),
                           ring_vertices_.size());
    retroeng::render::Material outer = retroeng::render::Material::flat(
        outer_colour, retroeng::editor::SelectionOutline::state);
    outer.unfogged = true;
    retroeng::render::Material inner = retroeng::render::Material::flat(
        inner_colour, retroeng::editor::SelectionOutline::state);
    inner.unfogged = true;
    renderer_->draw_lines(ring_, 0, outer_count_, outer);
    renderer_->draw_lines(
        ring_, outer_count_,
        static_cast<int>(ring_vertices_.size()) - outer_count_, inner);
}

void TerrainModeView::circle(const Vec3& centre, float radius) {
    if (radius <= 0.0f) {
        return;
    }

    const auto at = [&](int i) {
        const float a = i * tau / ring_segments;
        const float x = centre.x + std::cos(a) * radius;
        const float z = centre.z + std::sin(a) * radius;
        return Vec3{x, BrushMath::height_at(*model_, x, z) + ring_lift, z};
    };

    Vec3 previous = at(0);
    for (int i = 1; i <= ring_segments; ++i) {
        const Vec3 next = at(i);
        ring_vertices_.push_back(Vertex{previous, no_uv, 0xFFFFFFFFu});
        ring_vertices_.push_back(Vertex{next, no_uv, 0xFFFFFFFFu});
        previous = next;
    }
}

void TerrainModeView::build(int chunk) {
    const int size = Terrain::chunk_cells;
    const int across = BrushMath::chunks_across(model_->corners());
    const int col = chunk % across * size;
    const int row = chunk / across * size;
    TerrainGeometry geometry = Terrain::geometry(
        [this](int c, int r) {
            return static_cast<double>(model_->height(c, r));
        },
        [this](int c, int r) { return model_->tile(c, r); }, layout_.sizes,
        layout_.slot, layout_.side, TerrainCells{col, row, size, size});
    // FLAT: the corners shaded by their normals, as FlatLevel's ground.
    if (surfaces_ == Surfaces::Flat) {
        FlatShade::smooth(geometry.vertices);
    }

    const std::vector<std::uint32_t>& indices = geometry.indices;
    if (chunks_[static_cast<std::size_t>(chunk)].is_none()) {
        chunks_[static_cast<std::size_t>(chunk)] = renderer_->create_dynamic_mesh(
            size * size * 4, size * size * 6);
    }

    counts_[static_cast<std::size_t>(chunk)] =
        static_cast<int>(indices.size());
    if (geometry.chunks.size() == std::size_t{1}) {
        bounds_[static_cast<std::size_t>(chunk)] =
            Bounds{geometry.chunks[0].min, geometry.chunks[0].max};
    }

    if (!indices.empty()) {
        renderer_->update_mesh(chunks_[static_cast<std::size_t>(chunk)],
                               geometry.vertices.data(), geometry.vertices.size(),
                               indices.data(), indices.size());
    }
}

}  // namespace skynet::editor
