// Port of SkyNet.Game/Weapons/WeaponRenderer.cs.

#include "render/weapons/weapon_renderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <memory>

#include "retroeng/render/renderer.h"
#include "retroeng/render/vertex.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "render/enhanced/effect_table.h"
#include "core/interpolation.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "assets/mods/sprite_models.h"
#include "world/sprite_rules.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::weapons {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Cull;
using retroeng::render::Material;
using retroeng::render::MeshHandle;
using retroeng::render::queues::alpha_test;
using retroeng::render::RenderState;
using retroeng::render::Vertex;

namespace {

/// The sprites' state: tested against what is behind, both faces.
constexpr RenderState sprite_state{alpha_test, Cull::None};

/// A muzzle flash in the enhanced look: added to the scene through `palette`
/// (WeaponRenderer::glow_palette), so the flare's dark rim adds nothing and
/// its cut-out's edge does not show.
Material glow(Material material, retroeng::render::Depth depth,
              retroeng::render::TextureHandle palette) {
    material.state = RenderState{retroeng::render::queues::transparent,
                                 Cull::None, retroeng::render::Blend::Add,
                                 depth};
    if (palette.index != 0) {
        material.palette = palette;
    }
    return material;
}

std::string lower_case(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    return text;
}

bool starts_with_ignore_case(const std::string& text, const char* prefix) {
    std::size_t i = 0;
    for (; prefix[i] != '\0'; ++i) {
        if (i >= text.size() ||
            std::tolower(static_cast<unsigned char>(text[i])) !=
                std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace

WeaponRenderer::WeaponRenderer(retroeng::render::Renderer& renderer,
                               const formats::GameData& data,
                               retroeng::render::TextureHandle palette,
                               mods::KeptSurfaces* kept)
    : renderer_(&renderer),
      data_(&data),
      textures_(std::make_unique<TextureStore>(&renderer, data)),
      palette_(palette),
      sprite_models_(renderer, palette, kept) {
    const Vertex vertices[4] = {
        {Vec3{-0.5f, -0.5f, 0.0f}, Vec2{0.0f, 1.0f}},
        {Vec3{0.5f, -0.5f, 0.0f}, Vec2{1.0f, 1.0f}},
        {Vec3{0.5f, 0.5f, 0.0f}, Vec2{1.0f, 0.0f}},
        {Vec3{-0.5f, 0.5f, 0.0f}, Vec2{0.0f, 0.0f}},
    };
    const std::uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
    quad_ = renderer.create_mesh(vertices, 4, indices, 6);

    if (const std::optional<formats::Palette> game = data.load_palette()) {
        std::vector<std::uint8_t> rgba(formats::Palette::colors * 4);
        for (int i = 0; i < formats::Palette::colors; ++i) {
            const std::size_t at = static_cast<std::size_t>(i) * 4;
            rgba[at] = game->r(i);
            rgba[at + 1] = game->g(i);
            rgba[at + 2] = game->b(i);
            rgba[at + 3] = 255;
        }
        const std::vector<std::uint8_t> glow =
            glow_palette(formats::ByteSpan{rgba.data(), rgba.size()});
        glow_palette_ = renderer.create_palette(glow.data(), glow.size());
    }
}

int WeaponRenderer::frames_of(int bank) {
    const Sprite* s = sprite(bank, 0);
    return s != nullptr ? s->texture.frames : 1;
}

void WeaponRenderer::map_released() {
    sprite_models_.release();
    sprites_.clear();
    models_.clear();
    textures_ = std::make_unique<TextureStore>(renderer_, *data_);
}

const WeaponRenderer::Sprite* WeaponRenderer::lobbed_sprite(
    const AmmoRecord& ammo) {
    return ammo.sprite > 0 ? sprite(ammo.sprite >> 7, ammo.sprite & 0x7F)
                           : nullptr;
}

int WeaponRenderer::lobbed_frame(const AmmoRecord& ammo,
                                 std::int64_t animation_ms) {
    const Sprite* s = lobbed_sprite(ammo);
    return s != nullptr ? s->texture.frame_at(animation_ms) : 0;
}

float WeaponRenderer::tumble_angle(const AmmoRecord& ammo,
                                   std::int64_t animation_ms) {
    constexpr float full_turn = 6.28318530718f;
    const Sprite* s = lobbed_sprite(ammo);
    if (SpriteRules::is_item(ammo.sprite) || s == nullptr ||
        !s->texture.animated()) {
        return 0.0f;
    }

    const GpuTexture& t = s->texture;
    const std::int64_t per =
        t.ms_per_frame > 0 ? t.ms_per_frame : GpuTexture::fallback_ms_per_frame;
    const std::int64_t cycle = static_cast<std::int64_t>(t.frames) * per;
    return static_cast<float>(animation_ms % cycle) /
           static_cast<float>(cycle) * full_turn;
}

retroeng::Vec3 WeaponRenderer::thrown_centre(const ProjectilePose& p,
                                             float height) {
    if (!p.planted) {
        return p.position;
    }

    return p.position + retroeng::Vec3{0.0f, height / 2.0f, 0.0f};
}

bool WeaponRenderer::draw_thrown_model(const ProjectilePose& p, float height,
                                       std::int64_t animation_ms) {
    if (SpriteRules::is_item(p.ammo.sprite)) {
        return false;
    }

    const std::shared_ptr<const mods::SpriteModel> model =
        mods::SpriteModels::drawn(p.ammo.sprite, look_now());
    if (!model) {
        return false;
    }

    const retroeng::Mat4 world = model->tumbled(
        thrown_centre(p, height), height, p.velocity, tumble_angle(p.ammo, animation_ms));
    sprite_models_.draw(*model, world,
                        static_cast<float>(animation_ms) / 1000.0f, thrown_seed);
    return true;
}

float WeaponRenderer::effect_scale(const EffectPose& e, int tex_max,
                                   Look look) {
    if (look == Look::Original && e.dos_scale > 0.0f) {
        return e.dos_scale;
    }
    return e.size / std::max(static_cast<float>(tex_max), 1.0f);
}

std::vector<Material> WeaponRenderer::preload(const WeaponTable& table) {
    std::vector<Material> materials;
    for (const AmmoRecord& a : table.ammo) {
        if (a.impact_bank > 0) {
            if (const Sprite* fx = sprite(a.impact_bank, 0)) {
                materials.push_back(fx->material);
            }
        }

        if (a.sprite > 0) {
            if (const Sprite* s = sprite(a.sprite >> 7, a.sprite & 0x7F)) {
                materials.push_back(s->material);
            }
        }

        if (!a.model.empty()) {
            if (const Model* m = model(a.model)) {
                for (const ModelMesh::Part& part : m->mesh.parts()) {
                    materials.push_back(part.material);
                }
            }
        }
    }

    if (const Sprite* flash = sprite(WeaponSystem::flash_bank, 0)) {
        materials.push_back(flash->material);
        if (glow_palette_.index != 0) {
            Material glowing = flash->material;
            glowing.palette = glow_palette_;
            materials.push_back(glowing);
        }
    }

    for (const PieceType& type : ImpactPieces::types()) {
        if (const Sprite* piece = sprite(type.sprite >> 7, type.sprite & 0x7F)) {
            materials.push_back(piece->material);
        }
    }

    return materials;
}

const WeaponRenderer::Sprite* WeaponRenderer::sprite(int bank, int record) {
    const std::pair<int, int> key{bank, record};
    auto found = sprites_.find(key);
    if (found == sprites_.end()) {
        std::optional<Sprite> made;
        if (const std::optional<GpuTexture> texture =
                textures_->get(bank, record, false)) {
            Sprite sprite_entry;
            sprite_entry.texture = *texture;
            sprite_entry.material =
                Material(texture->handle, palette_, Vec4::one(), texture->frames,
                         sprite_state);
            sprite_entry.material.unfogged = false;
            made = std::move(sprite_entry);
        }
        found = sprites_.emplace(key, std::move(made)).first;
    }
    return found->second ? &*found->second : nullptr;
}

const WeaponRenderer::Model* WeaponRenderer::model(const std::string& file) {
    const std::string key = lower_case(file);
    auto found = models_.find(key);
    if (found == models_.end()) {
        std::optional<Model> made;
        for (const char* archive_name : {"MDMDENMS.BSA", "MDMDOBJS.BSA"}) {
            if (!data_->exists(archive_name)) {
                continue;
            }

            const std::unique_ptr<formats::BsaArchive> archive =
                data_->open_archive(archive_name);
            if (!archive) {
                continue;
            }

            const std::optional<std::vector<std::uint8_t>> bytes =
                archive->read(file);
            if (!bytes || bytes->empty()) {
                continue;
            }

            const std::optional<formats::Model3D> parsed =
                formats::Model3D::parse(*bytes);
            if (!parsed) {
                continue;
            }

            std::optional<ModelMesh> built = ModelMesh::build(
                *renderer_, *parsed, *textures_, palette_,
                RenderState::double_sided(), true, bolt_shading);
            if (!built) {
                continue;
            }

            std::vector<ModelMesh::Part> parts;
            parts.reserve(built->parts().size());
            for (const ModelMesh::Part& part : built->parts()) {
                parts.push_back(shadowless(part));
            }
            std::optional<ModelMesh> mesh(std::in_place, built->mesh(),
                                          std::move(parts),
                                          built->triangles());

            // Which end is the nose: the side of the body's centre.
            float z = 0.0f;
            if (!parsed->vertices().empty()) {
                float sum = 0.0f;
                for (const formats::ModelVertex& vertex : parsed->vertices()) {
                    sum += formats::Model3D::to_y_up(vertex).z;
                }
                z = sum / static_cast<float>(parsed->vertices().size());
            }

            Model entry{std::move(*mesh), z > 0.0f};
            made = std::move(entry);
            break;
        }
        found = models_.emplace(key, std::move(made)).first;
    }
    return found->second ? &*found->second : nullptr;
}

void WeaponRenderer::apply(const std::optional<retroeng::render::Lighting>& lighting) {
    sprite_tint_ = lighting
                       ? std::optional<Vec4>(
                             enhanced::LookLighting::sprite_tint(*lighting))
                       : std::nullopt;
    ambient_ = lighting ? (lighting->sky + lighting->ground) * 0.5f
                        : Vec3::zero();
}

Vec2 WeaponRenderer::bolt_scale(const std::string& model, Look look) {
    if (!enhanced_laser(model, look)) {
        return Vec2{1.0f, 1.0f};
    }
    return Vec2{laser_across, laser_along};
}

Material WeaponRenderer::bolt_material(const Material& material,
                                       const std::string& model, Look look) {
    if (!enhanced_laser(model, look)) {
        return material;
    }
    Material core = material;
    core.shading = retroeng::render::Shading::Unlit;
    core.colour = Vec4{laser_core, laser_core, laser_core, 1.0f};
    return core;
}

bool WeaponRenderer::enhanced_laser(const std::string& model, Look look) {
    return look == Look::Enhanced && starts_with_ignore_case(model, "LASER");
}

ModelMesh::Part WeaponRenderer::shadowless(ModelMesh::Part part) {
    part.material.shadowless = true;
    return part;
}

Material WeaponRenderer::look(const Sprite& s, bool effect) const {
    Material material = s.material;
    if (!sprite_tint_) {
        return material;
    }

    if (effect) {
        material.shading = retroeng::render::Shading::Unlit;
        return material;
    }
    return enhanced::LookLighting::sprite_material(material, Look::Enhanced);
}

std::vector<std::uint8_t> WeaponRenderer::glow_palette(formats::ByteSpan rgba) {
    std::vector<std::uint8_t> glow(rgba.begin(), rgba.end());
    for (std::size_t i = 0; i + 3 < glow.size(); i += 4) {
        // Brightest channel 151 (the rim) -> 0, 216 (the flame's edge) -> 1.
        const int brightest = std::max({glow[i], glow[i + 1], glow[i + 2]});
        const float keep = std::clamp(
            static_cast<float>(brightest - glow_dark) /
                static_cast<float>(glow_full - glow_dark),
            0.0f, 1.0f);
        for (std::size_t c = 0; c < 3; ++c) {
            glow[i + c] = static_cast<std::uint8_t>(
                std::lround(static_cast<float>(glow[i + c]) * keep));
        }
    }
    return glow;
}

void WeaponRenderer::draw(WeaponSystem& weapons, const Vec3& eye) {
    capture(weapons, frame_);
    draw(frame_, eye);
}

void WeaponRenderer::capture(const WeaponSystem& weapons, WeaponFrame& frame,
                              float alpha) {
    frame.effects.clear();
    frame.effects.reserve(weapons.effects().size());
    for (const Effect& e : weapons.effects()) {
        frame.effects.push_back(EffectPose{e.kind, e.bank, e.record, e.size,
                                           e.frame(), e.position,
                                           e.dos_scale});
    }

    frame.projectiles.clear();
    frame.projectiles.reserve(weapons.projectiles().size());
    for (const Projectile& p : weapons.projectiles()) {
        frame.projectiles.push_back(ProjectilePose{
            p.lobbed(), p.ammo(), p.drawn_at(alpha), p.velocity,
            p.fuse.has_value()});
    }

    frame.pieces.assign(weapons.pieces.slots(),
                        weapons.pieces.slots() + weapons.pieces.high());
    // The pieces glide too (a sprite a tick apart would flicker).
    for (ImpactPieces::Piece& piece : frame.pieces) {
        piece.position =
            interpolation::lerp(piece.previous, piece.position, alpha);
    }

    frame.puffs.clear();
    frame.puffs.reserve(weapons.puffs().size());
    for (const BulletPuff& p : weapons.puffs()) {
        frame.puffs.push_back(PuffPose{p.at, p.normal, p.incoming, p.metal,
                                       p.scale, p.seed, p.age});
    }

    frame.blasts.clear();
    frame.blasts.reserve(weapons.blasts().size());
    for (const BlastCloud& b : weapons.blasts()) {
        frame.blasts.push_back(
            BlastPose{b.at, b.radius, b.seed, b.age});
    }
}

bool WeaponRenderer::draws_sprite(EffectKind kind, Look look) {
    if (kind == EffectKind::OwnFlash) {
        return false;
    }

    return kind != EffectKind::AddedFlash || look == Look::Enhanced;
}

void WeaponRenderer::draw(const WeaponFrame& weapons, const Vec3& eye) {
    draw(weapons, eye, 0);
}

void WeaponRenderer::draw(const WeaponFrame& weapons, const Vec3& eye,
                          std::int64_t animation_ms) {
    // The enhanced look with PARTICLES on draws impacts as dust (draw_puffs)
    // and explosions as fireballs and smoke (draw_blasts); their DOS sprites
    // only otherwise.
    const bool generated_look =
        sprite_tint_.has_value() && particles != ParticleLevel::Off;
    for (const EffectPose& e : weapons.effects) {
        const bool flash = e.kind == EffectKind::Flash ||
                           e.kind == EffectKind::AddedFlash;
        if (generated_look && generated(e.kind)) {
            continue;
        }

        if (!draws_sprite(e.kind, look_now())) {
            continue;
        }

        const Sprite* s = sprite(e.bank, e.record);
        if (s == nullptr) {
            continue;
        }

        const float scale = effect_scale(
            e, std::max(s->texture.width, s->texture.height), look_now());
        const int frame = std::min(e.frame, s->texture.frames - 1);
        Material material = look(*s, true);
        if (flash && sprite_tint_) {
            material = glow(material, retroeng::render::Depth::Test,
                            glow_palette_);
        }
        draw_billboard(material, eye, e.position,
                       static_cast<float>(s->texture.width) * scale,
                       static_cast<float>(s->texture.height) * scale, frame);
    }

    for (const ProjectilePose& p : weapons.projectiles) {
        if (p.lobbed && p.ammo.sprite > 0) {
            const Sprite* s = lobbed_sprite(p.ammo);
            if (s != nullptr) {
                const float scale = (p.ammo.sprite >> 7) == 200 ? 1.0f : sprite_scale;
                if (draw_thrown_model(
                        p, static_cast<float>(s->texture.height) * scale,
                        animation_ms)) {
                    continue;
                }

                const float height =
                    static_cast<float>(s->texture.height) * scale;
                draw_billboard(look(*s, false), eye, thrown_centre(p, height),
                               static_cast<float>(s->texture.width) * scale,
                               height,
                               s->texture.frame_at(animation_ms));
            }
        } else if (!p.lobbed && !p.ammo.model.empty() &&
                   p.velocity.length_squared() > 1e-6f) {
            const Model* m = model(p.ammo.model);
            if (m == nullptr) {
                continue;
            }

            const Vec3 dir = normalize(p.velocity);
            const Vec3 body = m->forward ? dir : -dir;
            const Vec3 up = std::fabs(body.y) > 0.99f ? Vec3::unit_x()
                                                      : Vec3::unit_y();
            const Vec3 x = normalize(cross(up, body));
            const Vec3 y = cross(body, x);
            const Vec2 scale = bolt_scale(p.ammo.model, look_now());
            Mat4 world{};
            world(0, 0) = x.x * scale.x;
            world(0, 1) = x.y * scale.x;
            world(0, 2) = x.z * scale.x;
            world(0, 3) = 0.0f;
            world(1, 0) = y.x * scale.x;
            world(1, 1) = y.y * scale.x;
            world(1, 2) = y.z * scale.x;
            world(1, 3) = 0.0f;
            world(2, 0) = body.x * scale.y;
            world(2, 1) = body.y * scale.y;
            world(2, 2) = body.z * scale.y;
            world(2, 3) = 0.0f;
            world(3, 0) = p.position.x;
            world(3, 1) = p.position.y;
            world(3, 2) = p.position.z;
            world(3, 3) = 1.0f;
            for (const ModelMesh::Part& part : m->mesh.parts()) {
                m->mesh.draw(*renderer_, part,
                             bolt_material(part.material, p.ammo.model,
                                           look_now()),
                             0, world);
            }
        }
    }

    // The impact pieces: their sprite at the scenery's 1 unit a texel.
    for (int i = 0; i < weapons.piece_count(); ++i) {
        const ImpactPieces::Piece& p = weapons.slots()[i];
        if (!p.active || (p.flags & PieceType::flag_drawn) == 0) {
            continue;
        }

        const Sprite* s = sprite(p.sprite >> 7, p.sprite & 0x7F);
        if (s == nullptr) {
            continue;
        }

        draw_billboard(look(*s, false), eye, p.position,
                       static_cast<float>(s->texture.width) * SpriteRules::sprite_scale,
                       static_cast<float>(s->texture.height) * SpriteRules::sprite_scale,
                       ImpactPieces::frame_of(p, s->texture.frames));
    }

    draw_sparks(weapons);
    draw_puffs(weapons.puffs);
    draw_blasts(weapons.blasts);
}

// The enhanced look's explosions, bullet strikes and sparks (ImpactEffects),
// with PARTICLES on.
void WeaponRenderer::draw_blasts(const std::vector<BlastPose>& blasts) {
    if (sprite_tint_) {
        effects_.draw_blasts(*renderer_, blasts, particles, ambient_,
                             enhanced::EffectTable::current());
    }
}

void WeaponRenderer::draw_puffs(const std::vector<PuffPose>& puffs) {
    if (sprite_tint_) {
        effects_.draw_puffs(*renderer_, puffs, particles, ambient_,
                            enhanced::EffectTable::current());
    }
}

void WeaponRenderer::draw_sparks(const WeaponFrame& frame) {
    if (sprite_tint_) {
        effects_.draw_sparks(*renderer_, frame.pieces, particles,
                             enhanced::EffectTable::current());
    }
}

void WeaponRenderer::draw_drops(
    const std::vector<DroppedSprite>& drops, const Vec3& eye,
    std::int64_t now_ms) {
    drop_flames_.clear();
    const float seconds = static_cast<float>(now_ms) / 1000.0f;
    for (const DroppedSprite& drop : drops) {
        const Sprite* found = sprite(drop.sprite >> 7, drop.sprite & 0x7F);
        if (found == nullptr) {
            continue;
        }

        const float scale = SpriteRules::is_item(drop.sprite)
                                ? SpriteRules::item_scale
                                : SpriteRules::sprite_scale;
        const float width = static_cast<float>(found->texture.width) * scale;
        const float height = static_cast<float>(found->texture.height) * scale;

        // A mod's model in the enhanced look, standing where the sprite would.
        const Look picture = sprite_tint_ ? Look::Enhanced : Look::Original;
        if (const std::shared_ptr<const mods::SpriteModel> model =
                mods::SpriteModels::drawn(drop.sprite, picture)) {
            sprite_models_.draw(*model, drop.at, height, seconds, drop.id);
            continue;
        }

        Material material = this->look(*found, false);
        // The enhanced look's flame over a burning drop (instead of an
        // all-fire sprite).
        const enhanced::FireSpriteLook fire =
            enhanced::FireFlames::sprite_look(drop.sprite, particles);
        if (sprite_tint_ && fire != enhanced::FireSpriteLook::Dos) {
            if (const std::optional<enhanced::FireFlame> flame =
                    enhanced::FireFlames::of(drop.sprite, drop.at, width,
                                             height, drop.id)) {
                drop_flames_.push_back(*flame);
                if (fire == enhanced::FireSpriteLook::Hidden) {
                    continue;
                }

                if (fire_mask.index != 0) {
                    material.palette = fire_mask;
                }
            }
        }

        draw_billboard(material, eye,
                       drop.at + Vec3{0.0f, height / 2.0f, 0.0f}, width, height,
                       found->texture.frame_at(now_ms));
    }

    fire_flames_.draw(*renderer_, drop_flames_, particles, eye, seconds, true);
}

void WeaponRenderer::draw_flash(const Vec3& at, float size, const Vec3& eye) {
    const Sprite* s = sprite(WeaponSystem::flash_bank, 0);
    if (size <= 0.0f || s == nullptr) {
        return;
    }

    const float scale =
        size / static_cast<float>(
                   std::max({s->texture.width, s->texture.height, 1}));
    draw_billboard(glow(look(*s, true), retroeng::render::Depth::Off,
                        glow_palette_),
                   eye, at,
                   static_cast<float>(s->texture.width) * scale,
                   static_cast<float>(s->texture.height) * scale, 0);
}

void WeaponRenderer::draw_billboard(const Material& material, const Vec3& eye,
                                    const Vec3& at,
                                    float width, float height, int frame) {
    Vec3 back = eye - at;
    back = back.length_squared() > 1e-6f ? normalize(back) : Vec3::unit_z();
    const Vec3 up0 =
        std::fabs(back.y) > 0.99f ? Vec3::unit_z() : Vec3::unit_y();
    const Vec3 right = normalize(cross(up0, back));
    const Vec3 up = cross(back, right);
    Mat4 world{};
    world(0, 0) = right.x * width;
    world(0, 1) = right.y * width;
    world(0, 2) = right.z * width;
    world(0, 3) = 0.0f;
    world(1, 0) = up.x * height;
    world(1, 1) = up.y * height;
    world(1, 2) = up.z * height;
    world(1, 3) = 0.0f;
    world(2, 0) = back.x;
    world(2, 1) = back.y;
    world(2, 2) = back.z;
    world(2, 3) = 0.0f;
    world(3, 0) = at.x;
    world(3, 1) = at.y;
    world(3, 2) = at.z;
    world(3, 3) = 1.0f;
    renderer_->draw(quad_, 0, 6, material, frame, world);
}

}  // namespace skynet::weapons
