// Port of SkyNet.Game/Menu/AvatarPreview.cs.

#include "ui/menu/avatar_preview.h"

#include <algorithm>
#include <cmath>

#include "retroeng/render/frame_packet.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "assets/static_batch.h"

namespace skynet::menu {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::InsetContent;
using retroeng::render::InsetLayer;
using retroeng::render::RectF;
using retroeng::render::RenderState;
using retroeng::render::Renderer;
using retroeng::render::TextureHandle;
using retroeng::render::View;

namespace {

constexpr float pi = 3.14159265358979323846f;

}  // namespace

bool AvatarPreview::MeshKey::operator<(const MeshKey& other) const {
    if (file != other.file) {
        return file < other.file;
    }
    if (frame != other.frame) {
        return frame < other.frame;
    }
    return skin < other.skin;
}

AvatarPreview::AvatarPreview(Renderer& renderer, const formats::GameData& data)
    : renderer_(renderer), data_(data), models_(&data) {}

void AvatarPreview::draw(int number, const RectF& area, double seconds) {
    if (area.width <= 0.0f || area.height <= 0.0f || !ready()) {
        return;
    }

    const net::DmAvatarLook look = net::DmAvatarTable::get(number);
    const enemies::EnemyModelInfo* body = models_.get(look.idle_body);
    if (body == nullptr) {
        body = models_.get(look.body);
    }
    if (body == nullptr) {
        return;
    }

    const enemies::EnemyModelInfo* head =
        models_.get(body->file == look.idle_body ? look.idle_head : look.head);
    const int frame = static_cast<int>(seconds * idle_rate) %
                      std::max(1, body->frames);

    // The camera: level with the chest, far enough back that the whole body
    // fits the box's height.
    const retroeng::physics::Box& b = body->bounds;
    const float height = height_of(*body, head);
    const float fov = pi / 6.0f;
    const float distance = height * 0.54f / std::tan(fov * 0.5f);
    const Vec3 target{0.0f, height * 0.5f, 0.0f};
    const Vec3 eye{target.x, target.y + height * 0.08f, target.z + distance};
    const Mat4 view =
        Mat4::create_look_at(eye, target, Vec3{0.0f, 1.0f, 0.0f});
    const float aspect = area.width / area.height;
    const Mat4 projection =
        renderer_.reversed_z()
            ? retroeng::render::projection::reversed_infinite(fov, aspect, 4.0f)
            : Mat4::create_perspective_field_of_view(fov, aspect, 4.0f,
                                                     distance * 4.0f);
    Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    (rotation * projection).try_invert(clip_to_direction);

    const float centre = (b.min.x + b.max.x) * 0.5f;
    const float middle = (b.min.z + b.max.z) * 0.5f;
    const float turn =
        static_cast<float>(std::fmod(seconds * turn_rate, 2.0 * pi));
    const Mat4 world =
        Mat4::create_translation(Vec3{-centre, -b.min.y, -middle}) *
        Mat4::create_rotation_y(turn);
    renderer_.begin_inset(View{view * projection, clip_to_direction, eye}, area,
                          InsetContent::Own, InsetLayer::OverCanvas);
    const std::int64_t now = static_cast<std::int64_t>(seconds * 1000.0);
    draw_model(*body, frame, look, world, now);
    if (head != nullptr && frame < head->frames) {
        draw_model(*head, frame, look, world, now);
    }

    renderer_.end_inset();
}

float AvatarPreview::height_of(const enemies::EnemyModelInfo& body,
                               const enemies::EnemyModelInfo* head) {
    const float top = head != nullptr
                          ? std::max(body.bounds.max.y, head->bounds.max.y)
                          : body.bounds.max.y;
    return top - body.bounds.min.y;
}

bool AvatarPreview::ready() {
    if (textures_ && renderer_.exists(palette_)) {
        return true;
    }

    const std::optional<formats::Palette> palette = data_.load_palette();
    if (!palette) {
        return false;
    }

    std::uint8_t rgba[formats::Palette::colors * 4];
    for (int i = 0; i < formats::Palette::colors; ++i) {
        rgba[i * 4] = palette->r(i);
        rgba[i * 4 + 1] = palette->g(i);
        rgba[i * 4 + 2] = palette->b(i);
        rgba[i * 4 + 3] = 255;
    }

    palette_ = renderer_.create_palette(rgba, sizeof(rgba));
    textures_ = std::make_unique<TextureStore>(&renderer_, data_);
    meshes_.clear();
    return true;
}

void AvatarPreview::draw_model(const enemies::EnemyModelInfo& model,
                               int frame, const net::DmAvatarLook& look,
                               const Mat4& world, std::int64_t now_ms) {
    const MeshKey key{model.file, frame, look.skin};
    auto found = meshes_.find(key);
    if (found == meshes_.end() ||
        (found->second && !renderer_.exists(found->second->mesh()))) {
        StaticBatch batch;
        batch.add(ModelMesh::surfaces(*model.model, *textures_,
                                      std::clamp(frame, 0, model.frames - 1),
                                      true, look.skin_remap()),
                  Mat4::identity());
        found = meshes_.insert_or_assign(
            key, batch.build(renderer_, palette_, RenderState::solid())).first;
    }

    if (!found->second) {
        return;
    }

    const ModelMesh& mesh = *found->second;
    for (const ModelMesh::Part& part : mesh.parts()) {
        renderer_.draw(mesh.mesh(), part.first, part.count, part.material,
                       part.texture ? part.texture->frame_at(now_ms) : 0,
                       world);
    }
}

}  // namespace skynet::menu
