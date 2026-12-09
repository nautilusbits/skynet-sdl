#include "render/enhanced/effect_preview.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>

#include "retroeng/render/renderer.h"
#include "data/table_rows.h"
#include "render/enhanced/effect_table.h"
#include "gameplay/weapons/projectile.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::render::Renderer;

namespace {

std::string lower_case(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    return out;
}

bool is_explosion(const std::string& effect) {
    return effect == EffectTable::explosion ||
           effect == EffectTable::explosion_dust ||
           effect == EffectTable::explosion_debris ||
           effect == EffectTable::explosion_smoke;
}

bool is_impact(const std::string& effect) {
    return effect == EffectTable::impact_dust ||
           effect == EffectTable::impact_sparks;
}

}  // namespace

EffectPreview::EffectPreview() : pieces_(preview_pieces) {
    effect_ = EffectTable::fire;
}

float EffectPreview::duration(std::string_view effect) {
    const std::string name = lower_case(effect);
    if (is_explosion(name)) {
        return weapons::BlastCloud::max_life;
    }

    if (is_impact(name)) {
        return weapons::BulletPuff::max_life;
    }

    if (name == EffectTable::sparks) {
        return 1.0f;
    }

    return std::numeric_limits<float>::infinity();
}

void EffectPreview::spawn(std::string_view effect, const Vec3& at) {
    // Throws for a name the table does not know.
    EffectTable::reads(effect);
    effect_ = lower_case(effect);
    at_ = at;
    age_ = 0.0f;
}

void EffectPreview::advance(float seconds) {
    age_ += std::max(seconds, 0.0f);
    const float span = duration(effect_);
    if (age_ >= span) {
        age_ = std::fmod(age_, span);
    }
}

void EffectPreview::draw(Renderer& renderer, const data::EffectRow& row,
                         const Vec3& eye, ParticleLevel level,
                         const retroeng::render::Lighting* lighting) {
    if (lower_case(row.effect) != effect_) {
        throw std::invalid_argument("Row " + row.effect +
                                    " is not the preview's " + effect_);
    }

    std::optional<retroeng::render::Lighting> own;
    if (lighting == nullptr) {
        own = renderer.lighting();
        lighting = own.has_value() ? &*own : nullptr;
    }
    if (lighting == nullptr) {
        return;
    }

    EffectTable effects = EffectTable::current().with(row);
    const Vec3 ambient = (lighting->sky + lighting->ground) * 0.5f;
    if (effect_ == EffectTable::fire || effect_ == EffectTable::embers) {
        const FireFlame flame{at_, scale * 0.6f, scale, 0.0f, 1.3f};
        fire_.draw(renderer, {flame}, level, eye, age_, false, &effects);
    } else if (effect_ == EffectTable::smoke ||
               effect_ == EffectTable::motes) {
        draw_air(renderer, *lighting, effects, eye, level);
    } else if (is_explosion(effect_)) {
        impacts_.draw_blasts(
            renderer, {weapons::BlastPose{at_, scale, seed, age_}}, level,
            ambient, effects);
    } else if (is_impact(effect_)) {
        impacts_.draw_puffs(
            renderer,
            {weapons::PuffPose{at_, Vec3::unit_y(), -Vec3::unit_y(), true,
                               scale / default_scale, seed, age_}},
            level, ambient, effects);
    } else if (effect_ == EffectTable::sparks) {
        // Pieces thrown up and out of at_, each where it is at age_ (gravity
        // on).
        for (int i = 0; i < preview_pieces; ++i) {
            const Vec3 j = Atmosphere::hash3(i, 71) * 2.0f - Vec3::one();
            const Vec3 thrown{j.x * 220.0f,
                              260.0f + 160.0f * std::fabs(j.y),
                              j.z * 220.0f};
            weapons::ImpactPieces::Piece& piece =
                pieces_[static_cast<std::size_t>(i)];
            piece = weapons::ImpactPieces::Piece{};
            piece.position =
                at_ + thrown * age_ -
                Vec3{0.0f,
                     0.5f * weapons::ImpactPieces::gravity * age_ * age_, 0.0f};
            piece.velocity =
                thrown -
                Vec3{0.0f, weapons::ImpactPieces::gravity * age_, 0.0f};
            piece.age = age_;
            piece.life = duration(EffectTable::sparks);
            piece.phase = i * 16;
            piece.active = true;
        }
        impacts_.draw_sparks(renderer, pieces_, level, effects);
    }
}

void EffectPreview::draw_air(Renderer& renderer,
                             const retroeng::render::Lighting& lighting,
                             EffectTable& effects, const Vec3& eye,
                             ParticleLevel level) {
    // Only the shown effect's row counts: the others are silent in this table.
    for (const char* other :
         {EffectTable::smoke, EffectTable::motes}) {
        if (effect_ == other) {
            continue;
        }

        data::EffectRow zero = effects.at(other);
        zero.low = 0;
        zero.high = 0;
        effects = effects.with(zero);
    }

    atmosphere_.draw(renderer, lighting, level, false, eye, age_,
                     {SmokeSource{at_, scale}}, &effects);
}

}  // namespace skynet::enhanced
