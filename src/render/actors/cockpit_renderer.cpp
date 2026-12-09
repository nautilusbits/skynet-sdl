#include "render/actors/cockpit_renderer.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retroeng/render/renderer.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "gameplay/vehicles/vehicle_controller.h"

namespace skynet::actors {

using retroeng::render::RenderState;
using skynet::formats::BsaArchive;
using skynet::formats::ByteSpan;
using skynet::formats::Model3D;

CockpitRenderer::CockpitRenderer(retroeng::render::Renderer& renderer,
                                 formats::GameData& data,
                                 retroeng::render::TextureHandle palette,
                                 mods::KeptSurfaces* kept)
    : renderer_(renderer),
      data_(data),
      palette_(palette),
      textures_(&renderer, data),
      replaced_textures_(&renderer, data),
      replaced_(renderer, palette, replaced_textures_, kept) {}

const ModelMesh* CockpitRenderer::mesh(missions::VehicleMode mode) {
    if (mode == missions::VehicleMode::Foot) {
        return nullptr;
    }

    const auto found = meshes_.find(mode);
    if (found != meshes_.end()) {
        return found->second ? &*found->second : nullptr;
    }

    std::optional<ModelMesh> mesh;
    const char* file = vehicles::VehicleController::cockpit_model(mode);
    for (const char* archive : {"MDMDOBJS.BSA", "MDMDENMS.BSA"}) {
        if (!data_.exists(archive)) {
            continue;
        }

        try {
            const std::unique_ptr<BsaArchive> bsa = data_.open_archive(archive);
            const std::optional<std::vector<std::uint8_t>> bytes =
                bsa->read(file);
            if (!bytes || bytes->empty()) {
                continue;
            }

            std::optional<Model3D> model = Model3D::parse(ByteSpan{*bytes});
            if (!model) {
                continue;
            }

            std::optional<ModelMesh> built = ModelMesh::build(
                renderer_, *model, textures_, palette_, RenderState::solid());
            if (!built) {
                continue;
            }

            mesh = std::move(built);
            models_.emplace(mode, std::make_unique<Model3D>(std::move(*model)));
            // A mod's replacement is built with the DOS mesh, outside any
            // level's scope (the game context makes both cockpits): built
            // lazily while a map is up, it would go with that map's resources
            // on the next map change and leave a dead mesh cached.
            replaced_.mesh(file, *models_.at(mode), 0);
            break;
        } catch (const std::exception&) {
            // A broken archive or model: try the next one, as the C# using
            // block would leave it.
        }
    }

    const auto inserted = meshes_.emplace(mode, std::move(mesh));
    return inserted.first->second ? &*inserted.first->second : nullptr;
}

std::vector<Material> CockpitRenderer::materials() {
    std::vector<Material> out;
    for (const missions::VehicleMode mode : {missions::VehicleMode::Jeep, missions::VehicleMode::Hk}) {
        if (const ModelMesh* built = mesh(mode)) {
            for (const ModelMesh::Part& part : built->parts()) {
                out.push_back(flat(part));
            }
        }
    }
    const std::vector<Material> replaced = replaced_.materials();
    out.insert(out.end(), replaced.begin(), replaced.end());
    return out;
}

void CockpitRenderer::draw(const vehicles::VehicleController& vehicle, float alpha,
                           std::int64_t now_ms, bool enhanced) {
    draw(vehicle.mode(), vehicle.cockpit_world(alpha), now_ms, enhanced);
}

void CockpitRenderer::draw(missions::VehicleMode mode, const retroeng::Mat4& world,
                           std::int64_t now_ms, bool enhanced) {
    const ModelMesh* built = mesh(mode);
    if (built == nullptr) {
        return;
    }

    if (enhanced) {
        const auto model = models_.find(mode);
        if (model != models_.end()) {
            if (const std::shared_ptr<const ModelMesh> replaced = replaced_.mesh(
                    vehicles::VehicleController::cockpit_model(mode), *model->second, 0)) {
                replaced_.draw(*replaced, world);
                return;
            }
        }
    }

    for (const ModelMesh::Part& part : built->parts()) {
        renderer_.draw(built->mesh(), part.first, part.count, flat(part),
                       part.texture ? part.texture->frame_at(now_ms) : 0,
                       world);
    }
}

Material CockpitRenderer::flat(const ModelMesh::Part& part) {
    Material material = part.material;
    material.unfogged = true;
    return material;
}

}  // namespace skynet::actors
