// Port of SkyNet.Game/Net/AvatarRenderer.cs.

#include "render/actors/avatar_renderer.h"

#include <algorithm>
#include <cstddef>
#include <string>

#include "retroeng/render/renderer.h"
#include "gameplay/enemies/enemy_models.h"
#include "render/level.h"
#include "core/load_progress.h"
#include "assets/static_batch.h"
#include "assets/texture_store.h"

namespace skynet::actors {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::Material;
using retroeng::render::RenderState;

AvatarRenderer::AvatarRenderer(retroeng::render::Renderer& renderer,
                               enemies::EnemyModels& models,
                               skynet::TextureStore& textures,
                               skynet::Level& level)
    : renderer_(renderer),
      models_(models),
      textures_(textures),
      level_(&level),
      replaced_(renderer, level.palette(), textures, level.kept()) {}

void AvatarRenderer::prepare(const std::vector<net::DmAvatarLook>& looks,
                             LoadProgress* progress) {
    const std::vector<Wanted> all = wanted(models_, looks);
    if (progress != nullptr) {
        progress->begin(static_cast<int>(all.size()));
    }
    for (const Wanted& w : all) {
        build(w);
        if (progress != nullptr) {
            progress->step();
        }
    }
}

void AvatarRenderer::build(const Wanted& wanted) {
    const enemies::EnemyModelInfo& model = *wanted.model;
    if (level_->enhanced() &&
        replaced_.mesh(model.file, *model.model, wanted.frame)) {
        return;
    }

    mesh(model, wanted.frame, wanted.skin);
}

std::vector<AvatarRenderer::Wanted> AvatarRenderer::wanted(
    enemies::EnemyModels& models, const std::vector<net::DmAvatarLook>& looks) {
    using Skin = std::optional<std::pair<int, int>>;

    // The files once each, in order: skinned bodies and heads, then the
    // plain guns and the fallback body.
    std::vector<std::pair<std::string, Skin>> files;
    const auto add = [&files](const std::string& file, const Skin& skin) {
        if (file.empty() ||
            std::find(files.begin(), files.end(), std::make_pair(file, skin)) !=
                files.end()) {
            return;
        }
        files.emplace_back(file, skin);
    };
    for (const net::DmAvatarLook& look : looks) {
        add(look.body, look.skin_remap());
        add(look.head, look.skin_remap());
    }
    for (const net::DmAvatarLook& look : looks) {
        for (int record = 0; record < net::DmAvatarTable::gun_count; ++record) {
            const std::string* gun = net::DmAvatarTable::gun(look.number, record);
            if (gun != nullptr) {
                add(*gun, std::nullopt);
            }
        }
    }
    add(net::DmAvatar::fallback_body, std::nullopt);

    std::vector<Wanted> out;
    for (const auto& [file, skin] : files) {
        const enemies::EnemyModelInfo* model = models.get(file);
        if (model == nullptr) {
            continue;
        }
        for (int frame = 0; frame < model->frames; ++frame) {
            out.push_back(Wanted{model, frame, skin});
        }
    }

    // The vehicles: one frame each.
    for (const char* file : {net::DmVehicleModels::parked_jeep, net::DmVehicleModels::parked_hk, net::DmVehicleModels::driven_jeep, net::DmVehicleModels::jeep_turret,
                             net::DmVehicleModels::jeep_barrel, net::DmVehicleModels::driven_hk}) {
        const enemies::EnemyModelInfo* model = models.get(file);
        if (model != nullptr) {
            out.push_back(Wanted{model, 0, std::nullopt});
        }
    }
    return out;
}

void AvatarRenderer::draw(const net::DmFrame& caught, std::int64_t now_ms) {
    if (caught.nav_outline != nullptr && !caught.nav_outline->empty()) {
        if (!nav_lines_) {
            nav_lines_ = std::make_unique<DmNavLines>(renderer_);
        }
        nav_lines_->draw(*caught.nav_outline, caught.nav_paths);
    }

    for (const net::DmBody& a : caught.bodies) {
        if (a.vehicle != missions::VehicleMode::Foot) {
            draw_vehicle(a.vehicle, a.position, a.car_yaw, a.yaw - a.car_yaw,
                         true, now_ms);
            continue;
        }

        const net::DmAvatarLook& look = a.look;
        std::string head_file = look.head;
        std::optional<std::pair<int, int>> skin = look.skin_remap();
        const enemies::EnemyModelInfo* body = models_.get(look.body);
        int frame = a.frame;
        const std::string* gun_file = a.gun;
        if (body == nullptr) {
            body = models_.get(net::DmAvatar::fallback_body);
            head_file.clear();
            skin.reset();
            gun_file = nullptr;
            frame = a.t800_frame;
        }

        if (body == nullptr) {
            continue;
        }

        const Mat4 world =
            Mat4::create_translation(Vec3{0.0f, -body->foot_y, 0.0f}) *
            Mat4::create_rotation_y(a.yaw) *
            Mat4::create_translation(a.position);
        std::optional<int> shade;
        if (!level_->outdoor()) {
            shade = level_->shade_at(a.position + Vec3{0.0f, 40.0f, 0.0f});
        }

        draw_model(*body, frame, shade, world, now_ms, skin);
        if (!head_file.empty()) {
            const enemies::EnemyModelInfo* head = models_.get(head_file);
            if (head != nullptr && frame < head->frames) {
                draw_model(*head, frame, shade, world, now_ms, skin);
            }
        }

        // The gun in hand: its own model on the body's frame and place
        // (DOS's actor +0x61).
        const enemies::EnemyModelInfo* gun =
            gun_file != nullptr ? models_.get(*gun_file) : nullptr;
        if (gun != nullptr && frame < gun->frames) {
            draw_model(*gun, frame, shade, world, now_ms);
        }
    }

    for (const net::DmParked& v : caught.parked) {
        draw_vehicle(v.kind, v.position, v.yaw, 0.0f, false, now_ms);
    }
}

void AvatarRenderer::draw_vehicle(missions::VehicleMode kind, const Vec3& at,
                                  float yaw, float turret, bool driven,
                                  std::int64_t now_ms) {
    const std::pair<const char*, const char*> files =
        kind == missions::VehicleMode::Hk
            ? (driven ? std::pair<const char*, const char*>{net::DmVehicleModels::driven_hk, net::DmVehicleModels::parked_hk}
                      : std::pair<const char*, const char*>{net::DmVehicleModels::parked_hk, net::DmVehicleModels::driven_hk})
            : (driven ? std::pair<const char*, const char*>{net::DmVehicleModels::driven_jeep,
                                                            net::DmVehicleModels::parked_jeep}
                      : std::pair<const char*, const char*>{net::DmVehicleModels::parked_jeep,
                                                            net::DmVehicleModels::driven_jeep});
    const std::string file = models_.get(files.first) != nullptr ? files.first
                                                                : files.second;
    const enemies::EnemyModelInfo* body = models_.get(file);
    if (body == nullptr) {
        return;
    }

    const Mat4 place =
        Mat4::create_rotation_y(yaw) * Mat4::create_translation(at);
    const Mat4 world =
        Mat4::create_translation(Vec3{0.0f, -body->foot_y, 0.0f}) * place;
    std::optional<int> shade;
    if (!level_->outdoor()) {
        shade = level_->shade_at(at + Vec3{0.0f, 40.0f, 0.0f});
    }

    draw_model(*body, 0, shade, world, now_ms);
    if (file != net::DmVehicleModels::driven_jeep) {
        return;
    }

    const enemies::EnemyModelInfo* top = models_.get(net::DmVehicleModels::jeep_turret);
    if (top == nullptr) {
        return;
    }

    // Model space is Y up from the body's foot; the turret turns about its own
    // upright.
    const float roof = body->bounds.max.y - body->foot_y;
    const Mat4 spin = Mat4::create_rotation_y(turret);
    draw_model(*top, 0, shade,
               Mat4::create_translation(Vec3{0.0f, roof - top->bounds.min.y,
                                             0.0f}) *
                   spin * place,
               now_ms);

    const enemies::EnemyModelInfo* barrel = models_.get(net::DmVehicleModels::jeep_barrel);
    if (barrel != nullptr) {
        const float mid =
            roof + (top->bounds.max.y - top->bounds.min.y) * 0.5f;
        const float centre =
            (barrel->bounds.min.y + barrel->bounds.max.y) * 0.5f;
        draw_model(*barrel, 0, shade,
                   Mat4::create_translation(Vec3{0.0f, mid - centre, 0.0f}) *
                       spin * place,
                   now_ms);
    }
}

std::vector<Material> AvatarRenderer::materials() const {
    std::vector<Material> materials;
    for (const auto& [key, mesh] : meshes_) {
        (void)key;
        if (!mesh) {
            continue;
        }
        for (const ModelMesh::Part& part : mesh->parts()) {
            materials.push_back(part.material);
        }
    }
    for (Material& material : replaced_.materials()) {
        materials.push_back(std::move(material));
    }
    return materials;
}

void AvatarRenderer::draw_model(const enemies::EnemyModelInfo& model,
                                int frame, const std::optional<int>& shade,
                                const Mat4& world, std::int64_t now_ms,
                                std::optional<std::pair<int, int>> skin) {
    if (level_->enhanced()) {
        const std::shared_ptr<const ModelMesh> replaced = replaced_.mesh(
            model.file, *model.model,
            std::clamp(frame, 0, model.frames - 1));
        if (replaced) {
            replaced_.draw(*replaced, world);
            return;
        }
    }

    const ModelMesh* built = mesh(model, frame, skin);
    if (built == nullptr) {
        return;
    }

    for (const ModelMesh::Part& part : built->parts()) {
        Material material = part.material;
        if (shade) {
            material.shade = shade;
        }
        // With the part's box: a pass that cannot see it (a far lamp's
        // shadow face) skips the draw.
        built->draw(renderer_, part, material,
                    part.texture ? part.texture->frame_at(now_ms) : 0, world);
    }
}

const ModelMesh* AvatarRenderer::mesh(const enemies::EnemyModelInfo& model,
                                      int frame,
                                      std::optional<std::pair<int, int>> skin) {
    const int clamped = std::clamp(frame, 0, model.frames - 1);
    const MeshKey key{model.file, clamped, skin ? skin->second : -1};
    auto found = meshes_.find(key);
    if (found == meshes_.end()) {
        StaticBatch batch;
        batch.add(ModelMesh::surfaces(*model.model, textures_, clamped, true,
                                      skin),
                  Mat4::identity());
        found = meshes_
                    .emplace(key, batch.build(renderer_, level_->palette(),
                                              RenderState::solid()))
                    .first;
    }
    return found->second ? &*found->second : nullptr;
}

}  // namespace skynet::actors
