// Port of SkyNet.Game/Automap/AutomapView.cs.

#include "ui/automap/automap_view.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/render/material.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "ui/automap/automap_index.h"
#include "ui/automap/automap_screen.h"
#include "gameplay/automap/automap_seen.h"
#include "world/collision/level_collision.h"
#include "render/level.h"
#include "ui/menu/menu_painter.h"
#include "gameplay/player/player_controller.h"
#include "assets/static_batch.h"
#include "world/terrain.h"
#include "assets/texture_store.h"

namespace skynet::automap {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::Cull;
using retroeng::render::Material;
using retroeng::render::RectF;
using retroeng::render::RenderState;
using retroeng::render::Shading;
using retroeng::render::TextureHandle;
using skynet::GpuTexture;
using retroeng::render::View;

namespace {

/// A record's model file ("CRATE.3D"), or empty.
std::string file_of(const formats::MapFile& map,
                    const formats::MapEntity& entity) {
    if (entity.name_index < 0 ||
        entity.name_index >= static_cast<int>(map.names().size())) {
        return {};
    }
    const std::string& name =
        map.names()[static_cast<std::size_t>(entity.name_index)];
    return name.empty() ? std::string() : name + ".3D";
}

}  // namespace

AutomapView::AutomapView(retroeng::render::Renderer& renderer,
                         const formats::GameData& data)
    : renderer_(renderer), data_(data) {}

void AutomapView::draw_art(menu::MenuPainter& p, const AutomapScreen& screen) {
    p.fill_window(menu::MenuPainter::black);
    p.image(grid, game_palette, 0, grid_top);
    p.image(top_bar, game_palette, 0, 0);
    p.image(bottom_bar, game_palette, 0, bottom_top);
    if (screen.hovered() != AutomapButton::None) {
        p.cel(lit_art, static_cast<int>(screen.hovered()),
              menu::LayoutPoint{0, 0}, game_palette);
    }
}

void AutomapView::draw_scene(Level& level,
                             const behaviour::EntityPoses* poses,
                             const AutomapScreen& screen,
                             const AutomapIndex& index,
                             const AutomapSeen& seen, const RectF& area) {
    if (area.width <= 0.0f || area.height <= 0.0f) {
        return;
    }

    if (&level != level_) {
        placed_.clear();
        arrow_.reset();
        level_ = &level;
    }

    const AutomapCamera& camera = screen.camera();
    const Vec3 eye = camera.eye();
    // DOS aims the automap the soldier's way with its own pitch, which in this
    // engine leaves the kept eye (and so the player's own cell) outside the
    // inset's frame; looking at the kept eye keeps the arrow in view.
    const Mat4 view =
        Mat4::create_look_at(eye, camera.target(), Vec3::unit_y());

    // DOS's focal over the window's half height (its pixels 1.2 tall).
    const float fov =
        2.0f * std::atan(static_cast<float>(window.height) / 2.0f *
                         Level::dos_pixel_aspect / Level::dos_focal);
    const float aspect = area.width / area.height;
    const Mat4 projection =
        renderer_.reversed_z()
            ? retroeng::render::projection::reversed_infinite(fov, aspect,
                                                              near_clip)
            : Mat4::create_perspective_field_of_view(fov, aspect, near_clip,
                                                     far_clip);

    Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    if (!(rotation * projection).try_invert(clip_to_direction)) {
        clip_to_direction = Mat4::zero();
    }

    renderer_.begin_inset(View(view * projection, clip_to_direction, eye), area,
                          retroeng::render::InsetContent::Own,
                          retroeng::render::InsetLayer::OverCanvas);

    // No haze in the automap (DOS installs a no-op cue, 0x14a63c(-1)).
    if (level.outdoor() && level.ground() != nullptr) {
        Material ground = level.ground()->material();
        ground.unfogged = true;
        level.ground()->draw(renderer_, eye, far_clip, ground);
    }

    const AutomapStyle style = AutomapLight::style_of(level.detail);
    for (const AutomapEntry* entry : index.shown(seen, camera.target())) {
        draw_record(level, poses, entry->offset, style);
    }

    draw_arrow(level, screen);
    renderer_.end_inset();
}

void AutomapView::draw_record(Level& level,
                              const behaviour::EntityPoses* poses, int offset,
                              AutomapStyle style) {
    const PlacedAutomap* placed = placed_of(level, offset);
    if (placed == nullptr) {
        return;
    }

    // The mesh is placed and lit as the map put it; a mover's pose moves it
    // from there.
    Mat4 world = Mat4::identity();
    if (poses != nullptr) {
        behaviour::EntityPose pose;
        if (!poses->try_get_pose(offset, pose)) {
            return;
        }
        if (!pose.visible) {
            return;
        }
        world = pose.delta;
    }

    draw_placed(level, *placed, world, style);
}

void AutomapView::draw_arrow(Level& level, const AutomapScreen& screen) {
    const AutomapCamera& camera = screen.camera();
    const Vec3 at = camera.target() - Vec3::unit_y() * arrow_drop;
    const Mat4 place = Mat4::create_rotation_y(camera.heading()) *
                       Mat4::create_translation(at);
    if (!arrow_.has_value() || arrow_->first != place ||
        !renderer_.exists(arrow_->second.mesh.mesh())) {
        const std::optional<formats::Model3D> model =
            data_.load_model(arrow_model);
        std::optional<PlacedAutomap> built;
        if (model.has_value()) {
            built = build(level, *model, place);
        }
        arrow_ = built.has_value()
                     ? std::optional<std::pair<Mat4, PlacedAutomap>>(
                           std::make_pair(place, std::move(*built)))
                     : std::nullopt;
    }

    if (arrow_.has_value()) {
        draw_placed(level, arrow_->second, Mat4::identity(),
                    AutomapStyle::Textured);
    }
}

void AutomapView::draw_placed(Level& level, const PlacedAutomap& placed,
                              const Mat4& world, AutomapStyle style) {
    for (const ModelMesh::Part& part : placed.mesh.parts()) {
        Material material = part.material;
        if (style == AutomapStyle::Flat && part.texture.has_value()) {
            if (const int* colour = placed.colour_of(part.texture->handle)) {
                material = Material::flat_index(*colour, level.palette(),
                                                RenderState::solid());
                material.shade = 0;
                material.vertex_shade = true;
            }
        }

        material.unfogged = true;
        ModelMesh::Part drawn = part;
        drawn.material = material;
        placed.mesh.draw(renderer_, drawn, 0, world);
    }
}

const PlacedAutomap* AutomapView::placed_of(Level& level, int offset) {
    auto found = placed_.find(offset);
    if (found != placed_.end() &&
        (!found->second.has_value() ||
         renderer_.exists(found->second->mesh.mesh()))) {
        return found->second.has_value() ? &*found->second : nullptr;
    }

    std::optional<PlacedAutomap> built;
    const formats::MapEntity* entity =
        level.map().try_get_entity_at(offset);
    if (entity != nullptr) {
        const std::string file = file_of(level.map(), *entity);
        if (!file.empty()) {
            const std::optional<formats::Model3D> model =
                data_.load_model(file);
            if (model.has_value()) {
                built = build(level, *model,
                              LevelCollision::placement(*entity));
            }
        }
    }

    found = placed_.insert_or_assign(offset, std::move(built)).first;
    return found->second.has_value() ? &*found->second : nullptr;
}

std::optional<PlacedAutomap> AutomapView::build(Level& level,
                                               const formats::Model3D& model,
                                               const Mat4& place) {
    StaticBatch batch;
    batch.add(ModelMesh::surfaces(model, level.textures()), place,
              [](const Vec3&, const Vec3& normal) {
                  return AutomapLight::shade(normal);
              });
    {
        const std::vector<retroeng::render::Vertex> verts = batch.vertices();
    }
    std::optional<ModelMesh> mesh =
        batch.build(renderer_, level.palette(), RenderState::solid(),
                    /*vertex_shade=*/true);
    if (!mesh.has_value()) {
        return std::nullopt;
    }

    std::vector<std::pair<TextureHandle, int>> colours;
    std::set<int> words;
    for (const formats::ModelFace& face : model.faces()) {
        if (!face.is_solid_colour()) {
            words.insert(face.texture);
        }
    }
    for (int word : words) {
        const int bank = word >> 7;
        const int record = word & 0x7F;
        if (const std::optional<GpuTexture> texture =
                level.textures().get(bank, record, /*opaque=*/true)) {
            if (const formats::TextureRecord* row =
                    level.textures().record(bank, record)) {
                colours.emplace_back(texture->handle, row->colour);
            }
        }
    }
    return PlacedAutomap{std::move(*mesh), std::move(colours)};
}

}  // namespace skynet::automap
