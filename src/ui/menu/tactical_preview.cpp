// Port of SkyNet.Game/Menu/TacticalPreview.cs.

#include "ui/menu/tactical_preview.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

#include "retroeng/physics/primitives.h"
#include "retroeng/render/frame_packet.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "ui/menu/menu_layout.h"
#include "assets/static_batch.h"

namespace skynet::menu {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::InsetContent;
using retroeng::render::InsetLayer;
using retroeng::render::RectF;
using retroeng::render::RenderState;
using retroeng::render::Renderer;
using retroeng::render::View;

namespace {

constexpr float fov = 3.14159265358979323846f / 4.0f;
constexpr float fit_margin = 0.95f;
constexpr float eye_lift = 0.3f;
constexpr float pi = 3.14159265358979323846f;

}  // namespace

TacticalPreview::TacticalPreview(Renderer& renderer,
                                 const formats::GameData& data)
    : renderer_(renderer), data_(data) {}

std::optional<formats::Model3D> TacticalPreview::load(
    const formats::GameData& data, const std::string& name) {
    std::string file = name;
    for (char& c : file) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    file += ".3D";
    return data.load_model(file);
}

void TacticalPreview::draw(const std::string& name, const RectF& area,
                           double seconds) {
    if (area.width <= 0.0f || area.height <= 0.0f || !ready()) {
        return;
    }

    const std::optional<Entry> found = mesh_of(name);
    if (!found || !found->mesh) {
        return;
    }
    const ModelMesh& mesh = *found->mesh;

    // The camera: back far enough that the bounding sphere fits, a little
    // above the middle.
    const float distance = found->radius / std::tan(fov * 0.5f) * fit_margin;
    const Vec3 eye{0.0f, found->radius * eye_lift, distance};
    const Mat4 view =
        Mat4::create_look_at(eye, Vec3{0.0f, 0.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f});
    const float aspect = area.width / area.height;
    const float near_plane =
        std::max(1.0f, distance - found->radius * 2.0f);
    const Mat4 projection =
        renderer_.reversed_z()
            ? retroeng::render::projection::reversed_infinite(fov, aspect,
                                                              near_plane)
            : Mat4::create_perspective_field_of_view(
                  fov, aspect, near_plane, distance + found->radius * 2.0f);
    Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    (rotation * projection).try_invert(clip_to_direction);

    // Turned about its own centre, not a corner of its box.
    const float turn =
        static_cast<float>(std::fmod(seconds * turn_rate, 2.0 * pi));
    const Mat4 world = Mat4::create_translation(Vec3{-found->centre.x,
                                                     -found->centre.y,
                                                     -found->centre.z}) *
                       Mat4::create_rotation_y(turn);
    const std::int64_t now = static_cast<std::int64_t>(seconds * 1000.0);
    renderer_.begin_inset(View{view * projection, clip_to_direction, eye}, area,
                          InsetContent::Own, InsetLayer::OverCanvas);
    for (const ModelMesh::Part& part : mesh.parts()) {
        renderer_.draw(mesh.mesh(), part.first, part.count, part.material,
                       part.texture ? part.texture->frame_at(now) : 0, world);
    }

    renderer_.end_inset();
}

std::optional<formats::Palette> TacticalPreview::model_palette(
    const formats::GameData& data) {
    // The front image archive first, as MenuPainter finds the backdrop's
    // palette.
    std::optional<std::vector<std::uint8_t>> bytes;
    const auto [path, variant] = data.front_archive("MDMDIMGS.BSA");
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(path), error)) {
        if (const auto images = formats::BsaArchive::open(path, variant)) {
            bytes = images->read(std::string(MenuLayout::tactical_palette));
        }
    }

    if (!bytes) {
        bytes = data.col_bytes(std::string(MenuLayout::tactical_palette));
    }
    if (!bytes) {
        bytes = data.ui_palette_bytes();
    }
    return bytes ? formats::Palette::parse(*bytes) : std::nullopt;
}

bool TacticalPreview::ready() {
    if (textures_ && renderer_.exists(palette_)) {
        return true;
    }

    const std::optional<formats::Palette> palette = model_palette(data_);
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
    textures_ =
        std::make_unique<TextureStore>(&renderer_, data_, HdArt::DosOnly);
    meshes_.clear();
    return true;
}

std::optional<TacticalPreview::Entry> TacticalPreview::mesh_of(
    const std::string& name) {
    const std::string key = lower(name);
    auto found = meshes_.find(key);
    if (found != meshes_.end() &&
        (!found->second.mesh || renderer_.exists(found->second.mesh->mesh()))) {
        return found->second;
    }

    const std::optional<formats::Model3D> model = load(data_, name);
    if (!model || model->faces().empty()) {
        meshes_[key] = Entry{};
        return std::nullopt;
    }

    retroeng::physics::Box box = retroeng::physics::Box::empty();
    for (const formats::ModelVertex& vertex : model->vertices()) {
        const formats::Vec3f at = formats::Model3D::to_y_up(vertex);
        box = box.include(Vec3{at.x, at.y, at.z});
    }

    StaticBatch batch;
    batch.add(ModelMesh::surfaces(*model, *textures_), Mat4::identity());
    std::optional<ModelMesh> mesh =
        batch.build(renderer_, palette_, RenderState::solid());
    Entry entry;
    entry.mesh = std::move(mesh);
    entry.centre = Vec3{(box.min.x + box.max.x) * 0.5f,
                        (box.min.y + box.max.y) * 0.5f,
                        (box.min.z + box.max.z) * 0.5f};
    entry.radius =
        std::max(1.0f, (box.max - box.min).length() * 0.5f);
    meshes_[key] = entry;
    return entry;
}

std::string TacticalPreview::lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace skynet::menu
