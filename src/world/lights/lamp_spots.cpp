#include "world/lights/lamp_spots.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <memory>
#include <mutex>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/render/lights.h"
#include "data/embedded_lights.h"
#include "world/lights/level_lights.h"
#include "assets/mods/mod_content.h"
#include "world/lights/light_json.h"

namespace skynet::lights {

using retroeng::JsonDataException;
using retroeng::JsonItem;
using retroeng::JsonMember;
using retroeng::JsonPtr;
using retroeng::render::light_falloff::energy_at_ref;
using retroeng::render::PointLight;

namespace {

constexpr float pi = 3.14159265358979323846f;

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

/// C#'s string.Replace(".3D", "", OrdinalIgnoreCase): every occurrence gone.
std::string strip_model_suffix(std::string text) {
    const std::string suffix = ".3d";
    std::string out;
    std::size_t at = 0;
    while (at < text.size()) {
        if (at + suffix.size() <= text.size() &&
            lower(std::string_view(text).substr(at, suffix.size())) == suffix) {
            at += suffix.size();
            continue;
        }
        out.push_back(text[at]);
        ++at;
    }
    return out;
}

float degrees(float cosine) {
    return std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / pi;
}

/// A texture as a word (bank << 7 | record) or "BANK/RECORD".
int texture_word(const JsonItem& value) {
    if (value.kind() == retroeng::JsonKind::Number) {
        return value.as_int();
    }

    const std::string text = value.as_string();
    const std::size_t slash = text.find('/');
    if (slash != std::string::npos && text.find('/', slash + 1) == std::string::npos) {
        int bank = 0;
        int record = 0;
        const std::string_view bank_text(text.data(), slash);
        const std::string_view record_text(text.data() + slash + 1,
                                           text.size() - slash - 1);
        const auto bank_end =
            std::from_chars(bank_text.data(), bank_text.data() + bank_text.size(),
                            bank);
        const auto record_end = std::from_chars(
            record_text.data(), record_text.data() + record_text.size(), record);
        if (bank_end.ec == std::errc() &&
            bank_end.ptr == bank_text.data() + bank_text.size() &&
            record_end.ec == std::errc() &&
            record_end.ptr == record_text.data() + record_text.size() &&
            record >= 0 && record < 128) {
            return bank << 7 | record;
        }
    }

    throw value.error("\"texture\" is a word or \"BANK/RECORD\"");
}

Vec3 direction_of(const JsonItem& value) {
    const std::vector<JsonPtr>& items = value.items();
    if (items.size() != 3) {
        throw value.error("\"direction\" is [x, y, z] (y up)");
    }

    const Vec3 v{static_cast<float>(items[0]->as_double()),
                 static_cast<float>(items[1]->as_double()),
                 static_cast<float>(items[2]->as_double())};
    if (v.length_squared() > 1e-12f &&
        std::isfinite(v.x + v.y + v.z)) {
        return v.normalized();
    }
    throw value.error("\"direction\" must not be zero");
}

/// The mods' rows and hand lights, read as one.
struct Loaded {
    std::vector<LampOverride> rows;
    std::vector<HandLight> lights;
};

/// The rows of the mounted mods' file; none when it does not read.
Loaded load(const retroeng::VirtualFileSystem* files) {
    if (files == nullptr) {
        return {};
    }

    const std::optional<std::vector<std::uint8_t>> bytes =
        files->try_read_all_bytes(LampSpots::file_name);
    if (!bytes) {
        return {};
    }

    try {
        const std::string_view text(
            reinterpret_cast<const char*>(bytes->data()), bytes->size());
        return Loaded{LampSpots::parse(text), LampSpots::lights(text)};
    } catch (const JsonDataException& error) {
        retroeng::Log::warn("Mods", std::string(LampSpots::file_name) + ": " +
                                        error.what() +
                                        "; the lamps stay as derived");
        return {};
    }
}

/// The mounted mods' file, re-read when the mounted mods change.
const Loaded& mounted() {
    // The mods read and what they gave, kept under the gate: read from any
    // thread (workers too).
    static std::mutex gate;
    static std::shared_ptr<retroeng::VirtualFileSystem> from;
    static Loaded value;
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

/// The game's embedded lights file; empty for a game without one.
std::string_view shipped_text(formats::GameKind game) {
    switch (game) {
    case formats::GameKind::SkyNet:
        return data::embedded_light_text("skynet");
    case formats::GameKind::FutureShock:
        return data::embedded_light_text("futureshock");
    default:
        return {};
    }
}

/// C#'s invariant float text: the shortest that reads back (0.55, 1824).
std::string number(float value) {
    char text[64];
    const auto result = std::to_chars(text, text + sizeof(text), value);
    return std::string(text, result.ptr);
}

/// An optional as the bake input writes it: "-" when unset; a colour as .NET's
/// Vector3 text ("<1, 0.25, 0.2>").
std::string optional_text(const std::optional<float>& value) {
    return value ? number(*value) : "-";
}

std::string optional_text(const std::optional<Vec3>& value) {
    if (!value) {
        return "-";
    }
    return "<" + number(value->x) + ", " + number(value->y) + ", " +
           number(value->z) + ">";
}

}  // namespace

bool LampOverride::matches(int map_number, int key_number,
                           const std::optional<std::string>& lamp_model,
                           int lamp_texture) const {
    if (map && *map != map_number) {
        return false;
    }
    if (key && *key != key_number) {
        return false;
    }
    if (model &&
        (!lamp_model || lower(*model) != lower(*lamp_model))) {
        return false;
    }
    if (texture && (!lamp_model || *texture != lamp_texture)) {
        return false;
    }
    return true;
}

bool LampSpots::is_spot(const LampLight& lamp) {
    return !lamp.flicker && lamp.coherence >= min_coherence &&
           lamp.facing.length_squared() > 0.25f &&
           lamp.facing.y < EmissiveLamps::floor_ny;
}

PointLight LampSpots::derive(const LampLight& lamp, const Vec3& colour) {
    PointLight light(lamp.position, colour, lamp.range, lamp.energy);
    if (!is_spot(lamp)) {
        return light;
    }

    const bool ceiling = -lamp.facing.y >= ceiling_down;
    return ceiling ? light.as_spot(lamp.facing, ceiling_inner, ceiling_outer)
                   : light.as_spot(lamp.facing, wall_inner, wall_outer);
}

std::vector<LampOverride> LampSpots::rows_for(
    const std::vector<LampOverride>& rows, int map, int key,
    const std::optional<std::string>& model, int texture) {
    std::vector<LampOverride> out;
    for (const LampOverride& row : rows) {
        if (row.matches(map, key, model, texture)) {
            out.push_back(row);
        }
    }
    return out;
}

PointLight LampSpots::apply(const PointLight& light, const LampOverride& row,
                            const Vec3& facing) {
    PointLight out = light;
    if (row.srgb) {
        out.colour = LevelLights::linear(*row.srgb);
    }
    if (row.intensity) {
        out.energy = energy_at_ref(*row.intensity);
    }
    if (row.range) {
        out.range = *row.range;
    }

    const LampKind kind =
        row.kind ? *row.kind
                 : (out.is_spot() || row.direction || row.cone ? LampKind::Spot
                                                               : LampKind::Omni);
    if (kind == LampKind::Omni) {
        return out.as_spot(Vec3::zero(), 0.0f, 0.0f);
    }

    const Vec3 direction =
        row.direction
            ? *row.direction
            : (out.is_spot() ? out.spot_direction
                             : (facing.length_squared() > 0.25f
                                    ? facing
                                    : -Vec3::unit_y()));
    const float outer =
        row.cone ? *row.cone
                 : (out.is_spot() ? degrees(out.spot_cos_outer) : default_outer);
    const float inner =
        row.inner
            ? *row.inner
            : (out.is_spot() && !row.cone ? degrees(out.spot_cos_inner)
                                          : std::min(default_inner, outer * 0.5f));
    return out.as_spot(direction, inner, outer);
}

std::vector<LampOverride> LampSpots::parse(std::string_view utf8) {
    const JsonItem root = JsonItem::parse(utf8).as_object();
    LightJson::only(root, {"lamps", "lights"});
    std::vector<LampOverride> rows;
    if (const JsonItem* lamps = root.opt("lamps")) {
        for (const JsonPtr& item : lamps->items()) {
            const JsonItem& o = item->as_object();
            LightJson::only(o, {"map", "key", "model", "texture", "kind",
                                     "direction", "cone", "inner", "colour",
                                     "intensity", "range", "cut"});
            LampOverride row;
            if (const JsonItem* value = o.opt("map")) {
                row.map = value->as_int();
            }
            if (const JsonItem* value = o.opt("key")) {
                row.key = value->as_int();
            }
            if (const JsonItem* value = o.opt("model")) {
                row.model = strip_model_suffix(value->as_string());
            }
            if (const JsonItem* value = o.opt("texture")) {
                row.texture = texture_word(*value);
            }
            if (const JsonItem* value = o.opt("kind")) {
                const std::string kind = lower(value->as_string());
                if (kind == "spot") {
                    row.kind = LampKind::Spot;
                } else if (kind == "omni") {
                    row.kind = LampKind::Omni;
                } else {
                    throw value->error("\"kind\" is \"spot\" or \"omni\"");
                }
            }
            if (const JsonItem* value = o.opt("direction")) {
                row.direction = direction_of(*value);
            }
            row.cone = LightJson::float_of(o, "cone");
            row.inner = LightJson::float_of(o, "inner");
            row.srgb = LightJson::colour_of(o, "colour");
            row.intensity = LightJson::float_of(o, "intensity");
            row.range = LightJson::float_of(o, "range");
            row.cut = LightJson::float_of(o, "cut");
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

std::vector<HandLight> LampSpots::lights(std::string_view utf8) {
    const JsonItem root = JsonItem::parse(utf8).as_object();
    std::vector<HandLight> out;
    const JsonItem* items = root.opt("lights");
    if (items == nullptr) {
        return out;
    }

    for (const JsonPtr& item : items->items()) {
        const JsonItem& o = item->as_object();
        LightJson::only(o, {"map", "position", "colour", "intensity", "range"});
        const JsonItem& p = o.member("position");
        const std::vector<JsonPtr>& xyz = p.items();
        if (xyz.size() != 3) {
            throw p.error("\"position\" is [x, y, z] (y up)");
        }

        HandLight light;
        light.map = o.member("map").as_int();
        light.position = Vec3{static_cast<float>(xyz[0]->as_double()),
                              static_cast<float>(xyz[1]->as_double()),
                              static_cast<float>(xyz[2]->as_double())};
        light.srgb = LightJson::colour_of(o, "colour");
        light.intensity = LightJson::float_of(o, "intensity");
        light.range = LightJson::float_of(o, "range");
        out.push_back(light);
    }
    return out;
}

std::vector<LampOverride> LampSpots::shipped(formats::GameKind game) {
    const std::string_view text = shipped_text(game);
    return text.empty() ? std::vector<LampOverride>{} : parse(text);
}

std::vector<HandLight> LampSpots::shipped_lights(formats::GameKind game) {
    const std::string_view text = shipped_text(game);
    return text.empty() ? std::vector<HandLight>{} : lights(text);
}

std::string LampSpots::shipped_rows_of(formats::GameKind game, int map) {
    std::string text;
    for (const HandLight& l : shipped_lights(game)) {
        if (l.map != map) {
            continue;
        }
        text += "light " + number(l.position.x) + "," + number(l.position.y) +
                "," + number(l.position.z) + " " + optional_text(l.srgb) + " " +
                optional_text(l.intensity) + " " + optional_text(l.range) + "\n";
    }

    for (const LampOverride& row : shipped(game)) {
        if (!row.texture || !row.cut || (row.map && *row.map != map)) {
            continue;
        }
        text += "cut " + std::to_string(*row.texture) + " " + number(*row.cut) +
                "\n";
    }
    return text;
}

const std::vector<LampOverride>& LampSpots::current() {
    return mounted().rows;
}

const std::vector<HandLight>& LampSpots::current_lights() {
    return mounted().lights;
}

}  // namespace skynet::lights
