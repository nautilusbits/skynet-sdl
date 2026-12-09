// Port of SkyNet.Game/Net/DmNavLines.cs: the nav mesh and the bots' paths drawn
// over the level (see dm_nav_lines.h).

#include "render/actors/dm_nav_lines.h"

#include <cstddef>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/material.h"
#include "retroeng/render/renderer.h"

namespace skynet::actors {

namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Material;
using retroeng::render::RenderState;
using retroeng::render::Vertex;

const Vec4 mesh_colour{0.2f, 0.9f, 1.0f, 1.0f};
const Vec4 path_colour{1.0f, 0.3f, 0.2f, 1.0f};

/// A flat colour, drawn whatever the haze.
Material unfogged_flat(const Vec4& colour) {
    Material material = Material::flat(colour, RenderState::solid());
    material.unfogged = true;
    return material;
}

}  // namespace

DmNavLines::DmNavLines(retroeng::render::Renderer& renderer)
    : renderer_(&renderer) {}

DmNavLines::~DmNavLines() {
    if (renderer_ == nullptr) {
        return;
    }
    if (!mesh_.is_none()) {
        renderer_->destroy(mesh_);
    }
    if (!paths_mesh_.is_none()) {
        renderer_->destroy(paths_mesh_);
    }
}

void DmNavLines::draw(const std::vector<Vertex>& outline_vertices,
                      const std::vector<Vertex>& paths) {
    if (renderer_ == nullptr || outline_vertices.empty()) {
        return;
    }

    if (mesh_.is_none()) {
        mesh_ = renderer_->create_dynamic_mesh(
            static_cast<int>(outline_vertices.size()), 0);
    }
    // The outline is built once per mesh: uploaded only when it changes.
    if (uploaded_ != static_cast<const void*>(outline_vertices.data()) ||
        uploaded_count_ != outline_vertices.size()) {
        renderer_->update_mesh(mesh_, outline_vertices.data(),
                               outline_vertices.size());
        uploaded_ = outline_vertices.data();
        uploaded_count_ = outline_vertices.size();
    }

    renderer_->draw_lines(mesh_, 0, static_cast<int>(outline_vertices.size()),
                          unfogged_flat(mesh_colour));
    if (paths.empty()) {
        return;
    }

    if (paths_mesh_.is_none() ||
        paths.size() > static_cast<std::size_t>(paths_count_)) {
        if (!paths_mesh_.is_none()) {
            renderer_->destroy(paths_mesh_);
        }
        paths_mesh_ =
            renderer_->create_dynamic_mesh(static_cast<int>(paths.size()), 0);
        paths_count_ = paths.size();
    }
    renderer_->update_mesh(paths_mesh_, paths.data(), paths.size());
    renderer_->draw_lines(paths_mesh_, 0, static_cast<int>(paths.size()),
                          unfogged_flat(path_colour));
}

}  // namespace skynet::actors
