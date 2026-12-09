#include "render/enhanced/shot_lights.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/render/lights.h"
#include "render/enhanced/game_lights.h"
#include "world/lights/level_lights.h"
#include "assets/mods/mod_content.h"
#include "world/lights/light_json.h"

namespace skynet::enhanced {

using retroeng::JsonItem;
using retroeng::JsonMember;
using retroeng::JsonPtr;
using retroeng::render::light_falloff::energy_at_ref;
using weapons::AmmoFamily;
using weapons::AmmoRecord;

namespace {

/// `text` in lower case (ASCII; the JSON names and models are ASCII).
std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

/// Whether `text` starts with `prefix`, ignoring case (C#'s OrdinalIgnoreCase).
bool starts_with_ignore_case(std::string_view text, std::string_view prefix) {
    if (prefix.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[i]);
        const auto b = static_cast<unsigned char>(prefix[i]);
        const auto folded = [](unsigned char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c - 'A' + 'a')
                                        : c;
        };
        if (folded(a) != folded(b)) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool ShotLightEntry::matches(const AmmoRecord& ammo_record) const {
    return (!ammo || *ammo == ammo_record.index) &&
           (!model || starts_with_ignore_case(ammo_record.model, *model));
}

const std::array<ShotClassLight, 3>& ShotLightTable::default_classes() {
    static const std::array<ShotClassLight, 3> classes{{
        // Kept small: a pistol round's hit lit a whole room, and the robots'
        // bolts in the haze turned rooms blue (owner, 2026-11-03).
        {250.0f, 0.45f, 140.0f, 0.6f, 0.08f},    // Hand
        {450.0f, 0.9f, 300.0f, 1.3f, 0.12f},     // Heavy
        // The jeep's and HK's rapid bolts at 900 u / 2.0 tinted the whole
        // screen blue (owner, 2026-11-03).
        {550.0f, 1.1f, 450.0f, 1.6f, 0.15f},     // Vehicle
    }};
    return classes;
}

const ShotLightTable& ShotLightTable::default_table() {
    static const ShotLightTable table(default_classes(), default_robot_class,
                                      {});
    return table;
}

ShotLightTable::ShotLightTable(std::array<ShotClassLight, 3> classes,
                               ShotClass robot_class,
                               std::vector<ShotLightEntry> entries)
    : classes_(std::move(classes)),
      robot_class_(robot_class),
      entries_(std::move(entries)) {}

std::size_t ShotLightTable::index_of(ShotClass shot_class) {
    return static_cast<std::size_t>(shot_class);
}

const ShotClassLight& ShotLightTable::class_light(
    ShotClass shot_class) const {
    return classes_[index_of(shot_class)];
}

ShotClass ShotLightTable::class_of(const AmmoRecord& ammo) {
    return ammo.blasts() ? ShotClass::Vehicle
           : ammo.strength() >= heavy_damage ? ShotClass::Heavy
                                             : ShotClass::Hand;
}

std::optional<Vec3> ShotLightTable::laser_srgb(std::string_view model) {
    if (starts_with_ignore_case(model, "LASER1")) {
        return GameLights::laser_srgb();
    }
    if (starts_with_ignore_case(model, "LASER2")) {
        return GameLights::plasma_srgb();
    }
    if (starts_with_ignore_case(model, "LASER")) {
        return GameLights::robot_bolt_srgb();
    }
    return std::nullopt;
}

std::optional<ShotLight> ShotLightTable::for_ammo(const AmmoRecord& ammo,
                                                  bool robot) const {
    if (ammo.family != AmmoFamily::Bolt) {
        return std::nullopt;
    }

    std::optional<Vec3> srgb = laser_srgb(ammo.model);
    ShotClass shot_class = class_of(ammo);
    std::optional<float> radius;
    std::optional<float> intensity;
    std::optional<float> impact_radius;
    std::optional<float> impact_intensity;
    std::optional<float> impact_life;
    bool named = false;
    for (const ShotLightEntry& entry : entries_) {
        if (!entry.matches(ammo)) {
            continue;
        }

        named = true;
        if (entry.srgb) {
            srgb = entry.srgb;
        }
        if (entry.shot_class) {
            shot_class = *entry.shot_class;
        }
        if (entry.radius) {
            radius = entry.radius;
        }
        if (entry.intensity) {
            intensity = entry.intensity;
        }
        if (entry.impact_radius) {
            impact_radius = entry.impact_radius;
        }
        if (entry.impact_intensity) {
            impact_intensity = entry.impact_intensity;
        }
        if (entry.impact_life) {
            impact_life = entry.impact_life;
        }
    }

    if (!srgb) {
        if (!named) {
            return std::nullopt;
        }

        srgb = GameLights::rocket_srgb();
    }

    if (robot && shot_class < robot_class_) {
        shot_class = robot_class_;
    }

    const ShotClassLight& found = class_light(shot_class);
    return ShotLight{
        lights::LevelLights::linear(*srgb), radius.value_or(found.radius),
        energy_at_ref(intensity.value_or(found.intensity)),
        impact_radius.value_or(found.impact_radius),
        energy_at_ref(impact_intensity.value_or(found.impact_intensity)),
        std::max(impact_life.value_or(found.impact_life), 0.0f)};
}

ShotLightTable ShotLightTable::parse(std::string_view utf8,
                                     const ShotLightTable* over) {
    const ShotLightTable& base = over != nullptr ? *over : default_table();
    const JsonItem root = JsonItem::parse(utf8).as_object();
    std::array<ShotClassLight, 3> classes = base.classes_;
    ShotClass robot_class = base.robot_class_;
    std::vector<ShotLightEntry> entries = base.entries_;
    for (const JsonMember& m : root.members()) {
        if (m.first == "classes") {
            for (const JsonMember& k : m.second->members()) {
                const ShotClass cls = class_named(*k.second, k.first);
                const JsonItem& o = k.second->as_object();
                const ShotClassLight& current = classes[index_of(cls)];
                classes[index_of(cls)] = ShotClassLight{
                    lights::LightJson::float_of(o, "radius").value_or(current.radius),
                    lights::LightJson::float_of(o, "intensity").value_or(current.intensity),
                    lights::LightJson::float_of(o, "impactRadius")
                        .value_or(current.impact_radius),
                    lights::LightJson::float_of(o, "impactIntensity")
                        .value_or(current.impact_intensity),
                    lights::LightJson::float_of(o, "impactLife").value_or(current.impact_life)};
                lights::LightJson::only(o, {"radius", "intensity", "impactRadius",
                         "impactIntensity", "impactLife"});
            }
        } else if (m.first == "robotClass") {
            robot_class = class_named(*m.second, m.second->as_string());
        } else if (m.first == "shots") {
            for (const JsonPtr& item : m.second->items()) {
                const JsonItem& o = item->as_object();
                lights::LightJson::only(o, {"ammo", "model", "colour", "class", "radius",
                         "intensity", "impactRadius", "impactIntensity",
                         "impactLife"});
                ShotLightEntry entry;
                if (const JsonItem* ammo = o.opt("ammo")) {
                    entry.ammo = ammo->as_int();
                }
                if (const JsonItem* model = o.opt("model")) {
                    entry.model = model->as_string();
                }
                if (!entry.ammo && (!entry.model || entry.model->empty())) {
                    throw item->error(
                        "a shot names an \"ammo\" index or a \"model\"");
                }
                if (const JsonItem* cls = o.opt("class")) {
                    entry.shot_class = class_named(*cls, cls->as_string());
                }
                entry.srgb = lights::LightJson::colour_of(o, "colour");
                entry.radius = lights::LightJson::float_of(o, "radius");
                entry.intensity = lights::LightJson::float_of(o, "intensity");
                entry.impact_radius = lights::LightJson::float_of(o, "impactRadius");
                entry.impact_intensity = lights::LightJson::float_of(o, "impactIntensity");
                entry.impact_life = lights::LightJson::float_of(o, "impactLife");
                entries.push_back(std::move(entry));
            }
        } else {
            throw m.second->error("\"" + m.first +
                                  "\" is not a shots member (classes, "
                                  "robotClass, shots)");
        }
    }

    return ShotLightTable(classes, robot_class, std::move(entries));
}

const ShotLightTable& ShotLightTable::current() {
    // The mods read and what they gave, kept under the gate: read from any
    // thread (workers too).
    static std::mutex gate;
    static std::shared_ptr<retroeng::VirtualFileSystem> from;
    static ShotLightTable value = default_table();
    static bool loaded = false;

    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        mods::ModContent::files();
    const std::lock_guard<std::mutex> lock(gate);
    if (!loaded || files != from) {
        value = load(files.get());
        from = files;
        loaded = true;
    }
    return value;
}

ShotLightTable ShotLightTable::load(
    const retroeng::VirtualFileSystem* files) {
    if (files == nullptr) {
        return default_table();
    }

    const std::optional<std::vector<std::uint8_t>> bytes =
        files->try_read_all_bytes(file_name);
    if (!bytes) {
        return default_table();
    }

    try {
        return parse(std::string_view(
            reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    } catch (const retroeng::JsonDataException& error) {
        retroeng::Log::warn("Mods", std::string(file_name) + ": " +
                                        error.what() +
                                        "; the default shot lights stay");
        return default_table();
    }
}

ShotClass ShotLightTable::class_named(const JsonItem& at,
                                      std::string_view name) {
    const std::string key = lower(name);
    if (key == "hand") {
        return ShotClass::Hand;
    }
    if (key == "heavy") {
        return ShotClass::Heavy;
    }
    if (key == "vehicle") {
        return ShotClass::Vehicle;
    }
    throw at.error("\"" + std::string(name) +
                   "\" is not a class (hand, heavy, vehicle)");
}

}  // namespace skynet::enhanced
