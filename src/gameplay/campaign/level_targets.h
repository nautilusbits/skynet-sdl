#pragma once

// The current map's breakable records as weapon targets, and their models'
// radii.

#include <map>
#include <memory>
#include <set>
#include <vector>

#include "gameplay/weapons/damage.h"
#include "retroeng/core/math.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::formats {
class GameData;
class MapFile;
struct MapEntity;
}  // namespace skynet::formats

namespace skynet::campaign {

class LevelTargets {
public:
    /// Both must outlive it.
    LevelTargets(formats::GameData& data, DamageTargets& targets)
        : data_(data), targets_(targets) {}

    LevelTargets(const LevelTargets&) = delete;
    LevelTargets& operator=(const LevelTargets&) = delete;

    void add(const formats::MapFile& map,
             behaviour::LevelBehaviour& behaviour);
    void clear();
    /// A record that is no target any more.
    void unregister(int offset) { targets_.unregister_owner(offset); }
    /// The breakable meshes registered.
    int count() const noexcept { return static_cast<int>(offsets_.size()); }

    /// The model radius of the record at `offset` on `map` (null: no map).
    float record_radius(const formats::MapFile* map, int offset) const;
    /// DOS's 4r effect size (r the model radius in whole units, 0x120833 and
    /// FUN_00124793) as a texel scale.
    float dos_blast_scale(const formats::MapFile* map, int offset) const;

private:
    /// A breakable record as a weapon target, struck through its collision
    /// owner; a blast pads its distance with the model's radius (`pad`).
    class RecordTarget : public Damageable {
    public:
        RecordTarget(behaviour::LevelBehaviour& behaviour, int offset,
                     const retroeng::Vec3& centre, float pad)
            : behaviour_(&behaviour), offset_(offset), centre_(centre),
              pad_(pad) {}

        retroeng::Vec3 centre() const override { return centre_; }
        float radius() const override { return 0.0f; }
        float blast_pad() const override { return pad_; }
        bool alive() const override { return behaviour_->is_damageable(offset_); }
        void take_damage(const Damage& damage) override;

    private:
        behaviour::LevelBehaviour* behaviour_;
        int offset_;
        retroeng::Vec3 centre_;
        float pad_;
    };

    /// A billboard that answers hits (state bit 0x02: Bishop on Future Shock
    /// MAP.151, issue #59), struck as the sphere about its centre that holds
    /// its picture's height; it follows its record's jumps.
    class SpriteTarget : public Damageable {
    public:
        SpriteTarget(behaviour::LevelBehaviour& behaviour, int offset,
                     const retroeng::Vec3& record, float radius)
            : behaviour_(&behaviour), offset_(offset), record_(record),
              radius_(radius) {}

        retroeng::Vec3 centre() const override;
        float radius() const override { return radius_; }
        bool alive() const override { return behaviour_->is_damageable(offset_); }
        void take_damage(const Damage& damage) override;

    private:
        behaviour::LevelBehaviour* behaviour_;
        int offset_;
        retroeng::Vec3 record_;
        float radius_;
    };

    /// A billboard's picture height; 0 when it has none.
    float sprite_height(const formats::MapEntity& e) const;
    float model_radius(const formats::MapFile& map, const formats::MapEntity& e,
                       std::map<int, float>& cache) const;

    formats::GameData& data_;
    DamageTargets& targets_;
    std::set<int> offsets_;
    std::map<int, std::unique_ptr<RecordTarget>> records_;
    std::vector<std::unique_ptr<SpriteTarget>> sprites_;
};

}  // namespace skynet::campaign
