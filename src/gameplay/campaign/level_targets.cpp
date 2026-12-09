#include "gameplay/campaign/level_targets.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/texture_bank.h"
#include "gameplay/weapons/weapon_system.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::campaign {

namespace {

// .3D header +0x0C: the model's radius in 1/256 units. DOS's blast on a record
// (FUN_00124886, v1.01) adds it to (R - d) where the soldier gets 40: a
// satchel fells a radar tower (r 150).
constexpr std::size_t model_radius_field = 0x0C;
constexpr float model_radius_unit = 256.0f;
// DOS's 4r effect size (0x120833, FUN_00124793).
constexpr float dos_blast_radii = 4.0f;

/// A billboard a shot may strike: not a marker, and not a proximity trigger
/// (MAP.329's pole @71EE has state 3 but is the room drop's walk-in gate).
bool is_shot_sprite(const formats::MapEntity& e) {
    return e.variant() == formats::MapEntityVariant::Sprite &&
           e.marker_type == -1 && !e.is_marker() &&
           !behaviour::ActRules::is_trigger(e.act_type);
}

}  // namespace

void LevelTargets::RecordTarget::take_damage(const Damage& damage) {
    // FUN_00124886 blasts only records with hit points left: a hit-flip
    // switch (state 0x02, no points) answers the shot, not its blast, which
    // would flip the chain back.
    if (damage.kind == DamageKind::Blast &&
        behaviour_->hp(offset_) <= 0.0f) {
        return;
    }
    behaviour_->hit(offset_, damage.points);
}

retroeng::Vec3 LevelTargets::SpriteTarget::centre() const {
    behaviour::EntityPose pose;
    if (!behaviour_->try_get_pose(offset_, pose)) {
        return record_;
    }
    return record_ + pose.delta.translation();
}

void LevelTargets::SpriteTarget::take_damage(const Damage& damage) {
    // FUN_00124886 blasts variant-1 records only: a billboard answers the
    // direct hit alone.
    if (damage.kind == DamageKind::Blast) {
        return;
    }
    behaviour_->hit(offset_, damage.points);
}

void LevelTargets::add(const formats::MapFile& map,
                       behaviour::LevelBehaviour& behaviour) {
    std::map<int, float> radii;
    for (const formats::MapEntity& entity : map.entities()) {
        if (!behaviour.is_damageable(entity.file_offset)) {
            continue;
        }

        if (entity.variant() == formats::MapEntityVariant::Mesh) {
            auto target = std::make_unique<RecordTarget>(
                behaviour, entity.file_offset,
                behaviour::BehaviourModel::position(entity),
                model_radius(map, entity, radii));
            targets_.register_owner(entity.file_offset, target.get());
            records_[entity.file_offset] = std::move(target);
            offsets_.insert(entity.file_offset);
            continue;
        }

        if (!is_shot_sprite(entity)) {
            continue;
        }

        // Struck as the sphere that holds the picture's height.
        const float height = sprite_height(entity);
        if (height <= 0.0f) {
            continue;
        }
        auto target = std::make_unique<SpriteTarget>(
            behaviour, entity.file_offset,
            behaviour::BehaviourModel::position(entity), height / 2.0f);
        targets_.add(target.get());
        sprites_.push_back(std::move(target));
    }
}

void LevelTargets::clear() {
    for (int offset : offsets_) {
        targets_.unregister_owner(offset);
    }
    offsets_.clear();
    records_.clear();

    for (const std::unique_ptr<SpriteTarget>& target : sprites_) {
        targets_.remove(target.get());
    }
    sprites_.clear();
}

float LevelTargets::sprite_height(const formats::MapEntity& e) const {
    const std::optional<formats::TextureBank> bank =
        data_.load_texture_bank(e.sprite_bank());
    const int record = e.sprite_record();
    if (!bank || record < 0 ||
        record >= static_cast<int>(bank->records().size())) {
        return 0.0f;
    }
    const formats::TextureRecord& t =
        bank->records()[static_cast<std::size_t>(record)];
    return t.is_empty() ? 0.0f : static_cast<float>(t.height);
}

float LevelTargets::dos_blast_scale(const formats::MapFile* map,
                                    int offset) const {
    return dos_blast_radii * std::floor(record_radius(map, offset)) /
           weapons::WeaponSystem::dos_scale_unit;
}

float LevelTargets::record_radius(const formats::MapFile* map,
                                  int offset) const {
    const formats::MapEntity* e =
        map != nullptr ? map->try_get_entity_at(offset) : nullptr;
    if (e == nullptr) {
        return Blast::pad;
    }
    std::map<int, float> cache;
    return model_radius(*map, *e, cache);
}

float LevelTargets::model_radius(const formats::MapFile& map,
                                 const formats::MapEntity& e,
                                 std::map<int, float>& cache) const {
    const auto known = cache.find(e.name_index);
    if (known != cache.end()) {
        return known->second;
    }

    float radius = Blast::pad;
    if (e.name_index >= 0 &&
        e.name_index < static_cast<int>(map.names().size())) {
        const std::optional<std::vector<std::uint8_t>> bytes = data_.model_bytes(
            map.names()[static_cast<std::size_t>(e.name_index)] + ".3D");
        if (bytes && bytes->size() >= formats::Model3D::header_size) {
            std::int32_t raw = 0;
            std::memcpy(&raw, bytes->data() + model_radius_field, sizeof raw);
            radius = static_cast<float>(raw) / model_radius_unit;
        }
    }

    cache[e.name_index] = radius;
    return radius;
}

}  // namespace skynet::campaign
