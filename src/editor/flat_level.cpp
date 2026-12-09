#include "editor/flat_level.h"

#include <cstdint>
#include <utility>
#include <vector>

#include "editor/flat_shade.h"
#include "render/level.h"
#include "world/baking/map_block.h"
#include "world/terrain.h"

namespace skynet::editor {

using retroeng::Vec4;
using retroeng::render::Material;
using retroeng::render::RenderState;
using retroeng::render::Vertex;

namespace {

/// The solids' colours, multiplied by FlatShade's grey.
constexpr Vec4 world_colour{0.86f, 0.86f, 0.84f, 1.0f};
constexpr Vec4 mover_colour{0.62f, 0.74f, 0.90f, 1.0f};
constexpr Vec4 ground_colour{0.78f, 0.72f, 0.58f, 1.0f};

/// `buckets`' triangles, faceted, appended to `out`.
void append(const std::vector<baking::BlockBucket>& buckets,
            std::vector<Vertex>& out) {
    for (const baking::BlockBucket& bucket : buckets) {
        const std::vector<Vertex> faces =
            FlatShade::faces(bucket.vertices, bucket.indices);
        out.insert(out.end(), faces.begin(), faces.end());
    }
}

}  // namespace

FlatLevel::FlatLevel(retroeng::render::Renderer& renderer, Level& level)
    : renderer_(renderer) {
    std::vector<Vertex> world;
    append(level.block().world, world);
    world_ = make(std::move(world));

    // Each mover at its first stage that loaded: where the map placed it.
    std::vector<Vertex> movers;
    for (const baking::BlockDynamic& dynamic : level.block().dynamic) {
        for (const auto& stage : dynamic.stages) {
            if (!stage) {
                continue;
            }
            append(*stage, movers);
            break;
        }
    }
    movers_ = make(std::move(movers));

    if (level.wld() == nullptr) {
        return;
    }

    // The ground as the level's: its corners, smooth normals, triangles.
    const TerrainGeometry ground = Terrain::build(
        *level.wld(),
        Terrain::layout(level.textures().bank(Terrain::tile_bank)));
    std::vector<Vertex> corners = ground.vertices;
    FlatShade::smooth(corners);
    std::vector<Vertex> triangles;
    triangles.reserve(ground.indices.size());
    for (const std::uint32_t index : ground.indices) {
        if (index < corners.size()) {
            triangles.push_back(corners[index]);
        }
    }
    ground_ = make(std::move(triangles));
}

void FlatLevel::draw(const Level& level) const {
    if (world_.count > 0) {
        renderer_.draw(world_.mesh, 0, world_.count,
                       Material::flat(world_colour, RenderState::solid()));
    }

    if (movers_.count > 0) {
        renderer_.draw(movers_.mesh, 0, movers_.count,
                       Material::flat(mover_colour, RenderState::solid()));
    }

    if (ground_.count > 0 && !level.hide_ground) {
        renderer_.draw(ground_.mesh, 0, ground_.count, ground_material());
    }
}

Material FlatLevel::ground_material() {
    return Material::flat(ground_colour, RenderState::double_sided());
}

FlatLevel::Part FlatLevel::make(std::vector<Vertex> vertices) {
    if (vertices.empty()) {
        return Part{};
    }

    return Part{renderer_.create_mesh(vertices.data(), vertices.size()),
                static_cast<int>(vertices.size())};
}

}  // namespace skynet::editor
