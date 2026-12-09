#pragma once

// Port of SkyNet.Game/Enhanced/ShotLights.cs: the laser and plasma shots' own
// light in the enhanced look (GameLights): a moving coloured point light on the
// bolt and a short flash where it strikes, by ammo record. The defaults are
// made from the ammo table itself, so SkyNET's and Future Shock's rows (and a
// mod's table) light alike:
//
//   a bolt whose model is LASER*        -> a laser: LASER1 red, LASER2 plasma
//                                          blue, LASER3 red-orange
//   class: blasts (the HK's, the jeep's) -> Vehicle; |damage| >= 100 -> Heavy;
//          else Hand
//          a robot's shot at least robot_class() (the robots' laser cannons)
//   other bolts (rockets): none here (GameLights' old bolt light)
//
// A mod overrides it with lights/shots.json (docs/modding.md):
//
//   { "classes": { "hand": { "radius": 500, "intensity": 0.7,
//                            "impactRadius": 450, "impactIntensity": 1.6,
//                            "impactLife": 0.12 }, ... },
//     "robotClass": "heavy",
//     "shots": [ { "ammo": 6, "model": "LASER1", "colour": [1, 0.3, 0.2],
//                  "class": "hand", "radius": 600, "intensity": 0.9,
//                  "impactRadius": 500, "impactIntensity": 2,
//                  "impactLife": 0.15 } ] }
//
// Every member is optional; a later shot row wins over an earlier one and over
// the defaults, field by field. A row may name a non-laser bolt (a rocket) to
// give it this light.

#include <array>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "gameplay/weapons/weapon_data.h"

namespace retroeng {
class JsonItem;
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::enhanced {

using retroeng::Vec3;

/// How strongly a shot lights the world: a hand weapon's bolt a little, a heavy
/// cannon's (a robot's, the biggest hand laser) more, a vehicle's (the HK's and
/// the jeep's blasting lasers) most.
enum class ShotClass { Hand, Heavy, Vehicle };

/// A class's light: the bolt's in flight (its reach in world units and its
/// intensity at 150 u) and its impact flash (reach, intensity, seconds, fading
/// linearly).
struct ShotClassLight {
    float radius = 0.0f;
    float intensity = 0.0f;
    float impact_radius = 0.0f;
    float impact_intensity = 0.0f;
    float impact_life = 0.0f;
};

/// One row of the table: which shots (an ammo record's index, or its model's
/// name prefix, e.g. "LASER2"; both given, both must match) and what it sets
/// (null: the default).
struct ShotLightEntry {
    std::optional<int> ammo;
    std::optional<std::string> model;
    std::optional<Vec3> srgb;
    std::optional<ShotClass> shot_class;
    std::optional<float> radius;
    std::optional<float> intensity;
    std::optional<float> impact_radius;
    std::optional<float> impact_intensity;
    std::optional<float> impact_life;

    bool matches(const weapons::AmmoRecord& ammo_record) const;
};

/// A shot's light, resolved: linear colour, the bolt's reach and energy, the
/// impact's.
struct ShotLight {
    Vec3 colour;
    float range = 0.0f;
    float energy = 0.0f;
    float impact_range = 0.0f;
    float impact_energy = 0.0f;
    float impact_life = 0.0f;
};

class ShotLightTable {
public:
    /// The file in a mod.
    static constexpr const char* file_name = "lights/shots.json";

    /// |damage| from which a non-blasting laser is heavy.
    static constexpr float heavy_damage = 100.0f;
    /// The robots' shots light at least as this class.
    static constexpr ShotClass default_robot_class = ShotClass::Heavy;

    /// The game's class lights.
    static const std::array<ShotClassLight, 3>& default_classes();
    /// The table without a mod.
    static const ShotLightTable& default_table();

    ShotLightTable(std::array<ShotClassLight, 3> classes,
                   ShotClass robot_class, std::vector<ShotLightEntry> entries);

    const std::array<ShotClassLight, 3>& classes() const { return classes_; }
    /// A class's light (every class has one).
    const ShotClassLight& class_light(ShotClass shot_class) const;
    ShotClass robot_class() const { return robot_class_; }
    const std::vector<ShotLightEntry>& entries() const { return entries_; }

    /// The default class of an ammo record (above).
    static ShotClass class_of(const weapons::AmmoRecord& ammo);
    /// The default colour (sRGB) of a laser model; null for a model that is not
    /// a laser.
    static std::optional<Vec3> laser_srgb(std::string_view model);

    /// The light of a shot of `ammo` (a robot's: `robot`), or null when it has
    /// none here (not a bolt, not a laser and no row names it).
    std::optional<ShotLight> for_ammo(const weapons::AmmoRecord& ammo,
                                      bool robot = false) const;

    /// Reads a lights/shots.json over `over` (null: the defaults). Throws
    /// retroeng::JsonDataException when it does not read.
    static ShotLightTable parse(std::string_view utf8,
                                const ShotLightTable* over = nullptr);

    /// The table of the mounted mods (the highest mod with the file wins), else
    /// the defaults; a file that does not read is logged and the defaults kept.
    static const ShotLightTable& current();

    /// The class named "hand", "heavy" or "vehicle" (any case); throws
    /// otherwise.
    static ShotClass class_named(const retroeng::JsonItem& at,
                                 std::string_view name);

private:
    /// `index` of a class in classes().
    static std::size_t index_of(ShotClass shot_class);

    static ShotLightTable load(const retroeng::VirtualFileSystem* files);

    std::array<ShotClassLight, 3> classes_;
    ShotClass robot_class_;
    std::vector<ShotLightEntry> entries_;
};

}  // namespace skynet::enhanced
