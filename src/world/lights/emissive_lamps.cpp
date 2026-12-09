#include "world/lights/emissive_lamps.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "retroeng/render/lights.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/texture_bank.h"
#include "formats/wld_terrain.h"
#include "assets/emission_classifier.h"
#include "world/lights/lamp_spots.h"
#include "world/lights/level_lights.h"
#include "world/sprite_rules.h"
#include "assets/fire_sprites.h"

namespace skynet::lights {

using retroeng::render::light_falloff::energy_at_ref;
using formats::GameData;
using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;
using formats::Model3D;
using formats::ModelFace;
using formats::Palette;
using formats::TextureBank;
using formats::TextureRecord;
using formats::Vec2f;
using formats::Vec3f;
using formats::WldTerrain;

namespace {

constexpr float tau = 6.28318530717958647692f;

Vec3 to_vec3(const Vec3f& v) { return Vec3{v.x, v.y, v.z}; }
Vec2 to_vec2(const Vec2f& v) { return Vec2{v.x, v.y}; }

/// A texture's loose file: TEXTURE.NNN.
std::string texture_name(int bank) {
    std::string out = "TEXTURE.";
    std::string digits = std::to_string(bank);
    out.append(digits.size() < 3 ? 3 - digits.size() : 0, '0');
    out += digits;
    return out;
}

struct Accumulator {
    float weight = 0.0f;
    Vec3 centre;
    Vec3 normal;
    Vec3 min;
    Vec3 max;
    /// The main texture so far and its weight; the lit weight per texture.
    int texture = -1;
    float texture_weight = 0.0f;
    std::map<int, float> textures;
};

struct CellLamp {
    float weight = 0.0f;
    int mesh = 0;
    int order = 0;
    Vec3 centre;
    Vec3 normal;
    float extent = 0.0f;
    float coherence = 0.0f;
    int texture = -1;
};

/// Which way a lit patch faces in the world, which sets where its lamp hangs.
enum class Patch { Ceiling, Wall, Floor };

/// A merged lamp gathered over the mesh cells lit in its merge_cell (sums
/// weighted by lit area).
struct WorldCell {
    float weight = 0.0f;
    float heaviest = 0.0f;
    float extent = 0.0f;
    float energy = 0.0f;
    Vec3 position;
    Vec3 facing;
    Vec3 coherent;
    Vec3 min;
    Vec3 max;
    CellLamp main;
    bool lifted = false;
};

/// A lit fixture sprite's steady lamp: colour (sRGB), intensity at 150 u,
/// range, and the bulb's height over the sprite's foot as a share of the
/// sprite's height.
struct Bulb {
    Vec3 srgb;
    float intensity = 0.0f;
    float range = 0.0f;
    float height = 0.0f;
};

/// The pendants of bank 204 drawn lit (204/15 broken and 204/17 switched off
/// give none).
const std::map<int, Bulb>& lit_bulbs() {
    static const Vec3 white{1.0f, 0.94f, 0.84f};
    static const Vec3 red{1.0f, 0.25f, 0.2f};
    static const std::map<int, Bulb> table{
        {26121, Bulb{white, 0.15f, 700.0f, 0.4f}},   // 204/009 hanging bulb
        {26123, Bulb{white, 0.15f, 700.0f, 0.2f}},   // 204/011 short
        {26130, Bulb{white, 0.15f, 700.0f, 0.06f}},  // 204/018 long
        {26131, Bulb{red, 0.15f, 700.0f, 0.06f}},    // 204/019 long, red
    };
    return table;
}

bool is_bulb(int sprite_index) { return lit_bulbs().count(sprite_index) != 0; }

/// How far across and up or down from a lit bulb a map light is its light:
/// MAP.604 puts them 3-98 u across, 59-83 u under; MAP.292 25 u across, 96 u
/// under.
constexpr float bulb_reach = 128.0f;
constexpr float bulb_fall = 160.0f;

float across(const Vec3& a, const Vec3& b) {
    return Vec2{a.x - b.x, a.z - b.z}.length();
}

/// The shipped rows' texture cuts for a map (a later row over an earlier one).
std::map<int, float> cuts_of(formats::GameKind game, int number) {
    std::map<int, float> cuts;
    for (const LampOverride& row : LampSpots::shipped(game)) {
        if (row.texture && row.cut && (!row.map || *row.map == number)) {
            cuts[*row.texture] = *row.cut;
        }
    }
    return cuts;
}

}  // namespace

// ---- the light records ------------------------------------------------------

const Vec3& EmissiveLamps::colour() {
    static const Vec3 value{1.0f, 0.94f, 0.84f};
    return value;
}

const Vec3& EmissiveLamps::fire_colour() {
    static const Vec3 value{1.0f, 0.58f, 0.22f};
    return value;
}

float EmissiveLamps::flicker_scale(float seconds, float phase) {
    return 0.82f + 0.12f * std::sin(seconds * 9.3f + phase) +
           0.06f * std::sin(seconds * 23.7f + phase * 2.0f);
}

float EmissiveLamps::phase_of(int seed) {
    const std::uint32_t mixed =
        static_cast<std::uint32_t>(seed) * 2654435761u % 1000u;
    return static_cast<float>(mixed) / 1000.0f * tau;
}

// ---- the lit mask -----------------------------------------------------------

LitMask::LitMask(int width, int height, std::vector<bool> lit, int scan_size)
    : width_(width), height_(height), scan_size_(scan_size), lit_(std::move(lit)) {}

bool LitMask::at(const Vec2& uv) const {
    if (width_ <= 0 || height_ <= 0) {
        return false;
    }
    int x = static_cast<int>(std::floor(uv.x * static_cast<float>(width_))) %
            width_;
    int y = static_cast<int>(std::floor(uv.y * static_cast<float>(height_))) %
            height_;
    if (x < 0) {
        x += width_;
    }
    if (y < 0) {
        y += height_;
    }
    const std::size_t index =
        static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
        static_cast<std::size_t>(x);
    return index < lit_.size() && lit_[index];
}

// ---- sampling ---------------------------------------------------------------

int EmissiveLamps::lit_samples(const LitMask& mask, const Vec2& u0,
                               const Vec2& u1, const Vec2& u2,
                               std::vector<Vec2>& hits) {
    hits.clear();
    const float edge = std::max({(u1 - u0).length(), (u2 - u0).length(),
                                 (u2 - u1).length()});
    const float px = edge * static_cast<float>(mask.scan_size());
    // 14 per texture repeat: Godot capped at 14 whatever the repeats, and FS
    // MAP.129's ceilings tile 479/1 four times, every sample at u = k/7,
    // beside its 6-texel strip.
    const int repeats = std::max(1, static_cast<int>(std::ceil(edge)));
    const int n = std::clamp(static_cast<int>(px / texels_per_sample),
                             samples_min, samples_max * repeats);
    int total = 0;
    for (int i = 0; i <= n; ++i) {
        for (int j = 0; j <= n - i; ++j) {
            const float s = static_cast<float>(i) / static_cast<float>(n);
            const float t = static_cast<float>(j) / static_cast<float>(n);
            ++total;
            if (mask.at(u0 + (u1 - u0) * s + (u2 - u0) * t)) {
                hits.push_back(Vec2{s, t});
            }
        }
    }
    return total;
}

// ---- the classifier's masks -------------------------------------------------

std::optional<LitMask> EmissiveLamps::mask_of(
    const TextureRecord& record, const Palette& palette,
    const std::vector<bool>& lit_table, std::optional<float> max_fraction) {
    const EmissionResult r =
        EmissionClassifier::classify(record, palette, lit_table);
    const bool emissive =
        max_fraction
            ? r.counted_texels > 0 &&
                  r.lit_fraction >= EmissionClassifier::emission_min &&
                  r.lit_fraction <= *max_fraction
            : r.emissive;
    if (!emissive) {
        return std::nullopt;
    }

    std::vector<bool> lit(
        static_cast<std::size_t>(record.width) *
            static_cast<std::size_t>(record.height),
        false);
    for (std::size_t i = 0; i < lit.size() && i < record.pixels.size(); ++i) {
        const std::uint8_t index = record.pixels[i];
        lit[i] = index != 0 && lit_table[static_cast<std::size_t>(index)];
    }

    return LitMask(record.width, record.height, std::move(lit),
                   std::min(std::max(record.width, record.height) * godot_upscale,
                            EmissionClassifier::godot_scan));
}

// ---- a model's surfaces -----------------------------------------------------

std::optional<EmissiveMesh> EmissiveLamps::from_model(
    const Model3D& model, const Mat4& world, const MaskSource& mask) {
    const std::vector<formats::ModelVertex>& verts = model.vertices();
    if (verts.empty()) {
        return std::nullopt;
    }

    std::map<int, std::vector<const ModelFace*>> groups;
    for (const ModelFace& face : model.faces()) {
        if (face.is_solid_colour()) {
            continue;
        }
        groups[static_cast<int>(face.texture)].push_back(&face);
    }

    std::vector<EmissiveSurface> surfaces;
    for (const auto& [texture, faces] : groups) {
        const LitMask* m = mask(texture);
        if (m == nullptr) {
            continue;
        }

        std::vector<Vec3> positions;
        std::vector<Vec2> uvs;
        std::vector<Vec3> normals;
        std::vector<int> indices;
        for (const ModelFace* face : faces) {
            const std::vector<Vec2f> face_uvs =
                model.face_uvs(*face, m->width(), m->height());
            const Vec3f face_normal = model.face_normal(*face);
            const int at = static_cast<int>(positions.size());
            for (int k = 0; k < face->vertex_count(); ++k) {
                const std::size_t vertex = static_cast<std::size_t>(
                    face->indices[static_cast<std::size_t>(k)]);
                positions.push_back(to_vec3(Model3D::to_y_up(verts[vertex])));
                uvs.push_back(to_vec2(face_uvs[static_cast<std::size_t>(k)]));
                normals.push_back(to_vec3(face_normal));
            }

            for (const std::array<int, 3>& triangle :
                 Model3D::triangle_fan(*face)) {
                indices.push_back(at + triangle[0]);
                indices.push_back(at + triangle[1]);
                indices.push_back(at + triangle[2]);
            }
        }

        if (!indices.empty()) {
            surfaces.push_back(EmissiveSurface{*m, std::move(positions),
                                               std::move(uvs),
                                               std::move(normals),
                                               std::move(indices), texture});
        }
    }

    if (surfaces.empty()) {
        return std::nullopt;
    }

    const float max_float = std::numeric_limits<float>::max();
    Vec3 min{max_float, max_float, max_float};
    Vec3 max{-max_float, -max_float, -max_float};
    for (const formats::ModelVertex& vertex : verts) {
        const Vec3 p = to_vec3(Model3D::to_y_up(vertex));
        min = Vec3{std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = Vec3{std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }

    EmissiveMesh mesh;
    mesh.world = world;
    mesh.bounds_min = min;
    mesh.bounds_max = max;
    mesh.surfaces = std::move(surfaces);
    return mesh;
}

// ---- a map's lamps ----------------------------------------------------------

std::vector<LampLight> EmissiveLamps::for_map(
    const GameData& data, const MapFile& map, int number,
    std::optional<float> max_fraction) {
    const std::optional<formats::Palette> palette = data.load_palette();
    if (!palette) {
        throw std::invalid_argument("No game palette in the data folder.");
    }
    const std::vector<bool> lit_table = EmissionClassifier::lit_table(*palette);

    std::map<int, std::optional<TextureBank>> banks;
    auto bank = [&data, &banks](int n) -> const TextureBank* {
        auto it = banks.find(n);
        if (it == banks.end()) {
            it = banks.emplace(n, data.load_texture_bank(n)).first;
        }
        return it->second ? &*it->second : nullptr;
    };

    const std::map<int, float> cuts = cuts_of(data.game(), number);
    std::map<int, std::optional<LitMask>> masks;
    auto mask = [&](int word) -> const LitMask* {
        auto it = masks.find(word);
        if (it == masks.end()) {
            const TextureBank* b = bank(word >> 7);
            std::optional<LitMask> made;
            if (b != nullptr && !b->records().empty()) {
                const int index = std::clamp(
                    word & 0x7F, 0,
                    static_cast<int>(b->records().size()) - 1);
                const TextureRecord& r =
                    b->records()[static_cast<std::size_t>(index)];
                const auto cut = cuts.find(word);
                if (!r.is_empty() && cut != cuts.end()) {
                    made = mask_of(r, *palette,
                                   EmissionClassifier::lit_table(*palette,
                                                                 cut->second),
                                   max_fraction);
                } else if (!r.is_empty()) {
                    made = mask_of(r, *palette, lit_table, max_fraction);
                }
            }
            it = masks.emplace(word, std::move(made)).first;
        }
        return it->second ? &*it->second : nullptr;
    };

    std::map<std::string, std::optional<Model3D>> models;
    std::vector<EmissiveMesh> meshes;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Mesh || e.name_index < 0 ||
            e.name_index >= static_cast<int>(map.names().size()) ||
            map.names()[static_cast<std::size_t>(e.name_index)].empty()) {
            continue;
        }

        const std::string file =
            map.names()[static_cast<std::size_t>(e.name_index)] + ".3D";
        auto it = models.find(file);
        if (it == models.end()) {
            it = models.emplace(file, data.load_model(file)).first;
        }
        if (!it->second) {
            continue;
        }

        if (auto mesh = from_model(*it->second, placement_of(e), mask)) {
            mesh->model = map.names()[static_cast<std::size_t>(e.name_index)];
            mesh->entity = e.file_offset;
            meshes.push_back(std::move(*mesh));
        }
    }

    std::vector<LampLight> lamps = build(meshes);
    std::vector<LampLight> fires_out =
        fires(fire_sprites(data, map, number, bank, FireSprites::is_fire));
    lamps.insert(lamps.end(), std::make_move_iterator(fires_out.begin()),
                 std::make_move_iterator(fires_out.end()));
    const std::vector<LampLight> bulbs_out =
        bulbs(fire_sprites(data, map, number, bank, is_bulb));
    lamps.insert(lamps.end(), bulbs_out.begin(), bulbs_out.end());
    const std::vector<LampLight> hand_out =
        hand(LampSpots::shipped_lights(data.game()), number);
    lamps.insert(lamps.end(), hand_out.begin(), hand_out.end());
    return lamps;
}

// ---- the lamps --------------------------------------------------------------

namespace {

struct Placed {
    Vec3 world;
    float intensity = 0.0f;
    Patch kind = Patch::Wall;
};

/// Where a cell's lamp hangs and its intensity. A ceiling fitting keeps its
/// lamp `drop` under it; a wall patch lends it to the ceiling above: at least
/// ceiling_gap under the top of its mesh, dimmer (a lit wall panel's own lamp
/// made the wall the brightest thing); a floor panel or desk top hangs it
/// floor_rise over itself, dimmer, lighting the room around (lifted, it lit
/// the ceiling and left the floor black).
Placed place(const EmissiveMesh& mesh, const CellLamp& cell, const Vec3& facing) {
    using L = EmissiveLamps;
    if (facing.y <= -L::ceiling_ny) {
        return Placed{mesh.world.transform_point(cell.centre + cell.normal * L::drop),
                      L::intensity_at_ref, Patch::Ceiling};
    }

    if (facing.y >= L::floor_ny) {
        return Placed{
            mesh.world.transform_point(cell.centre + cell.normal * L::floor_rise),
            L::intensity_at_ref * L::wall_scale, Patch::Floor};
    }

    Vec3 world = mesh.world.transform_point(cell.centre + cell.normal * L::drop);
    world.y = std::max(world.y, L::top_y(mesh) - L::ceiling_gap);
    return Placed{world, L::intensity_at_ref * L::wall_scale, Patch::Wall};
}

Vec3 min_of(const Vec3& a, const Vec3& b) {
    return Vec3{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}

Vec3 max_of(const Vec3& a, const Vec3& b) {
    return Vec3{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

/// Each mesh cell's lamp placed in the world, merged with the others of its
/// merge_cell and facing (copies of a fitting overlapping in place). In
/// first-seen order.
std::vector<WorldCell> merge(const std::vector<EmissiveMesh>& meshes,
                             const std::vector<CellLamp>& cells) {
    constexpr float m_cell = EmissiveLamps::merge_cell;
    std::vector<WorldCell> merged;
    std::map<std::tuple<int, int, int, Patch>, std::size_t> index;
    for (const CellLamp& cell : cells) {
        const EmissiveMesh& mesh = meshes[static_cast<std::size_t>(cell.mesh)];
        const Vec3 patch = mesh.world.transform_point(cell.centre);
        Vec3 facing = mesh.world.transform_direction(cell.normal);
        facing = facing == Vec3::zero() ? facing : facing.normalized();
        const Placed at = place(mesh, cell, facing);

        WorldCell lamp;
        lamp.weight = cell.weight;
        lamp.heaviest = cell.weight;
        lamp.extent = cell.extent;
        lamp.energy = energy_at_ref(at.intensity);
        lamp.position = at.world * cell.weight;
        lamp.facing = facing * cell.weight;
        lamp.coherent = facing * cell.coherence * cell.weight;
        lamp.min = at.world;
        lamp.max = at.world;
        lamp.main = cell;
        lamp.lifted = at.kind == Patch::Wall;

        const std::tuple<int, int, int, Patch> key{
            static_cast<int>(std::floor(patch.x / m_cell)),
            static_cast<int>(std::floor(patch.y / m_cell)),
            static_cast<int>(std::floor(patch.z / m_cell)), at.kind};
        const auto found = index.find(key);
        if (found == index.end()) {
            index.emplace(key, merged.size());
            merged.push_back(lamp);
            continue;
        }

        WorldCell& m = merged[found->second];
        m.weight += lamp.weight;
        m.energy += lamp.energy;
        m.position += lamp.position;
        m.facing += lamp.facing;
        m.coherent += lamp.coherent;
        m.extent = std::max(m.extent, lamp.extent);
        m.min = min_of(m.min, at.world);
        m.max = max_of(m.max, at.world);
        if (lamp.heaviest > m.heaviest) {
            m.heaviest = lamp.heaviest;
            m.main = lamp.main;
        }
    }
    return merged;
}

}  // namespace

std::vector<LampLight> EmissiveLamps::build(
    const std::vector<EmissiveMesh>& meshes) {
    std::vector<CellLamp> cells;
    std::vector<Vec2> hits;
    for (int mi = 0; mi < static_cast<int>(meshes.size()); ++mi) {
        const EmissiveMesh& mesh = meshes[static_cast<std::size_t>(mi)];
        std::map<std::tuple<int, int, int>, Accumulator> local;
        std::vector<std::tuple<int, int, int>> order;
        for (const EmissiveSurface& s : mesh.surfaces) {
            for (std::size_t t = 0; t + 2 < s.indices.size(); t += 3) {
                const int ia = s.indices[t];
                const int ib = s.indices[t + 1];
                const int ic = s.indices[t + 2];
                const Vec3 a = s.positions[static_cast<std::size_t>(ia)];
                const Vec3 b = s.positions[static_cast<std::size_t>(ib)];
                const Vec3 c = s.positions[static_cast<std::size_t>(ic)];
                const Vec3 cross = retroeng::cross(b - a, c - a);
                const float area = cross.length() * 0.5f;
                if (area <= 0.0f) {
                    continue;
                }

                const int total =
                    lit_samples(s.mask, s.uvs[static_cast<std::size_t>(ia)],
                                s.uvs[static_cast<std::size_t>(ib)],
                                s.uvs[static_cast<std::size_t>(ic)], hits);
                if (hits.empty()) {
                    continue;
                }

                // The lit part of the triangle, not the triangle: a strip
                // across one corner of a wall quad puts the lamp under the
                // strip.
                Vec3 centre;
                for (const Vec2& bc : hits) {
                    centre += a + (b - a) * bc.x + (c - a) * bc.y;
                }

                const float count = static_cast<float>(hits.size());
                centre = centre * (1.0f / count);
                const float w = area * count / static_cast<float>(total);
                Vec3 n = s.normals[static_cast<std::size_t>(ia)] +
                         s.normals[static_cast<std::size_t>(ib)] +
                         s.normals[static_cast<std::size_t>(ic)];
                if (n == Vec3::zero()) {
                    n = cross;
                }

                const std::tuple<int, int, int> key{
                    static_cast<int>(std::floor(centre.x / cell)),
                    static_cast<int>(std::floor(centre.y / cell)),
                    static_cast<int>(std::floor(centre.z / cell))};
                auto it = local.find(key);
                if (it == local.end()) {
                    Accumulator fresh;
                    fresh.min = centre;
                    fresh.max = centre;
                    it = local.emplace(key, fresh).first;
                    order.push_back(key);
                }
                Accumulator& acc = it->second;

                const float tw = acc.textures[s.texture] + w;
                acc.textures[s.texture] = tw;
                if (tw > acc.texture_weight) {
                    acc.texture = s.texture;
                    acc.texture_weight = tw;
                }

                acc.weight += w;
                acc.centre += centre * w;
                acc.normal += n.normalized() * w;
                acc.min = Vec3{std::min(acc.min.x, centre.x),
                               std::min(acc.min.y, centre.y),
                               std::min(acc.min.z, centre.z)};
                acc.max = Vec3{std::max(acc.max.x, centre.x),
                               std::max(acc.max.y, centre.y),
                               std::max(acc.max.z, centre.z)};
            }
        }

        for (int k = 0; k < static_cast<int>(order.size()); ++k) {
            const Accumulator& acc = local[order[static_cast<std::size_t>(k)]];
            const Vec3 normal =
                acc.normal == Vec3::zero() ? Vec3::zero() : acc.normal.normalized();
            CellLamp lamp;
            lamp.weight = acc.weight;
            lamp.mesh = mi;
            lamp.order = k;
            lamp.centre = acc.centre * (1.0f / acc.weight);
            lamp.normal = normal;
            lamp.extent = (acc.max - acc.min).length();
            lamp.coherence = std::clamp(acc.normal.length() / acc.weight, 0.0f, 1.0f);
            lamp.texture = acc.texture;
            cells.push_back(lamp);
        }
    }

    std::vector<WorldCell> merged = merge(meshes, cells);

    // The brightest cells first, up to the budget (Godot's sort wasn't stable;
    // this one is).
    std::stable_sort(merged.begin(), merged.end(),
                     [](const WorldCell& x, const WorldCell& y) {
                         if (x.weight != y.weight) {
                             return y.weight < x.weight;
                         }
                         if (x.main.mesh != y.main.mesh) {
                             return x.main.mesh < y.main.mesh;
                         }
                         return x.main.order < y.main.order;
                     });

    const std::size_t count =
        std::min(merged.size(), static_cast<std::size_t>(max_lamps));
    std::vector<LampLight> lamps;
    lamps.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const WorldCell& c = merged[i];
        const EmissiveMesh& mesh = meshes[static_cast<std::size_t>(c.main.mesh)];
        const float extent = c.extent + (c.max - c.min).length();
        LampLight light;
        light.position = c.position / c.weight;
        light.colour = colour();
        light.range = std::clamp(extent * range_extent_scale + range_base,
                                 range_min, range_max);
        light.energy = c.energy;
        light.flicker = false;
        light.lifted = c.lifted;
        light.facing = c.facing == Vec3::zero() ? c.facing : c.facing.normalized();
        light.coherence = std::clamp(c.coherent.length() / c.weight, 0.0f, 1.0f);
        light.model = mesh.model;
        light.texture = c.main.texture;
        light.entity = mesh.entity;
        lamps.push_back(std::move(light));
    }
    return lamps;
}

std::vector<LampLight> EmissiveLamps::fires(
    const std::vector<FireSprite>& fire_sprites_in) {
    std::vector<LampLight> lamps;
    for (const FireSprite& f : fire_sprites_in) {
        if (!FireSprites::is_fire(f.sprite_index)) {
            continue;
        }

        auto info = FireSprites::kinds().find(f.sprite_index);
        const FireKind kind =
            info != FireSprites::kinds().end() ? info->second.first : FireKind::Flame;
        const float h_scale =
            info != FireSprites::kinds().end() ? info->second.second : 1.0f;
        float h = f.world_height * h_scale;
        float flame_base = 0.0f;
        switch (kind) {
            case FireKind::Camp:
                h *= 0.55f;
                break;
            case FireKind::Wreck:
                h *= 0.7f;
                break;
            case FireKind::Barrel:
                flame_base = h * 0.55f;
                h *= 0.6f;
                break;
            case FireKind::Flame:
                break;
        }

        const float intensity = std::clamp(h / fire_height_div,
                                           fire_intensity_min, fire_intensity_max);
        LampLight light;
        light.position = f.base + Vec3{0.0f, flame_base + h * fire_light_height, 0.0f};
        light.colour = fire_colour();
        light.range = std::clamp(h * fire_range_scale, fire_range_min, fire_range_max);
        light.energy = energy_at_ref(intensity);
        light.flicker = true;
        light.phase = phase_of(f.seed);
        lamps.push_back(std::move(light));
    }
    return lamps;
}

std::vector<LampLight> EmissiveLamps::bulbs(
    const std::vector<FireSprite>& sprites) {
    std::vector<LampLight> lamps;
    for (const FireSprite& s : sprites) {
        const auto found = lit_bulbs().find(s.sprite_index);
        if (found == lit_bulbs().end()) {
            continue;
        }

        const Bulb& b = found->second;
        LampLight light;
        light.position = s.base + Vec3{0.0f, s.world_height * b.height, 0.0f};
        light.colour = b.srgb;
        light.range = b.range;
        light.energy = energy_at_ref(b.intensity);
        light.texture = s.sprite_index;
        light.entity = s.seed;
        lamps.push_back(std::move(light));
    }
    return lamps;
}

std::vector<MapLight> EmissiveLamps::at_bulbs(
    const std::vector<MapLight>& map, const std::vector<LampLight>& lamps) {
    std::vector<Vec3> bulbs_at;
    for (const LampLight& l : lamps) {
        if (!l.flicker && l.model.empty() && is_bulb(l.texture)) {
            bulbs_at.push_back(l.position);
        }
    }

    std::vector<MapLight> moved = map;
    for (MapLight& light : moved) {
        if (!light.heads.empty()) {
            continue;
        }

        // The nearest bulb across (the first of equals, as C#'s stable
        // OrderBy).
        const Vec3 p = light.position;
        const Vec3* nearest = nullptr;
        for (const Vec3& b : bulbs_at) {
            if (across(b, p) > bulb_reach || std::abs(b.y - p.y) > bulb_fall) {
                continue;
            }
            if (nearest == nullptr || across(b, p) < across(*nearest, p)) {
                nearest = &b;
            }
        }
        if (nearest != nullptr) {
            light.position = *nearest;
        }
    }
    return moved;
}

std::vector<LampLight> EmissiveLamps::hand(const std::vector<HandLight>& rows,
                                           int map) {
    std::vector<LampLight> lamps;
    for (const HandLight& r : rows) {
        if (r.map != map) {
            continue;
        }

        LampLight light;
        light.position = r.position;
        light.colour = r.srgb.value_or(colour());
        light.range = r.range.value_or(LampSpots::hand_range);
        light.energy = energy_at_ref(r.intensity.value_or(intensity_at_ref));
        lamps.push_back(std::move(light));
    }
    return lamps;
}

// ---- placement --------------------------------------------------------------

float EmissiveLamps::top_y(const EmissiveMesh& mesh) {
    float top = std::numeric_limits<float>::lowest();
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{
            (i & 1) != 0 ? mesh.bounds_max.x : mesh.bounds_min.x,
            (i & 2) != 0 ? mesh.bounds_max.y : mesh.bounds_min.y,
            (i & 4) != 0 ? mesh.bounds_max.z : mesh.bounds_min.z};
        top = std::max(top, mesh.world.transform_point(corner).y);
    }
    return top;
}

Mat4 EmissiveLamps::placement_of(const MapEntity& entity) {
    return Mat4::create_rotation_y(static_cast<float>(entity.yaw_radians())) *
           Mat4::create_rotation_x(static_cast<float>(entity.pitch_radians())) *
           Mat4::create_rotation_z(-static_cast<float>(entity.roll_radians())) *
           Mat4::create_translation(Vec3{static_cast<float>(entity.x),
                                         -static_cast<float>(entity.y),
                                         -static_cast<float>(entity.z)});
}

// ---- the map's fires --------------------------------------------------------

std::vector<FireSprite> EmissiveLamps::fire_sprites(
    const GameData& data, const MapFile& map, int number, const BankSource& bank,
    const std::function<bool(int)>& wanted) {
    std::vector<FireSprite> out;
    std::optional<WldTerrain> wld;
    bool wld_loaded = false;
    std::map<int, std::optional<float>> heights;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Sprite || e.is_marker() ||
            e.marker_type != -1 || e.sprite_index < 0 ||
            !wanted(e.sprite_index)) {
            continue;
        }

        auto it = heights.find(e.sprite_index);
        if (it == heights.end()) {
            it = heights
                     .emplace(e.sprite_index,
                              sprite_height(data, e.sprite_bank(),
                                            e.sprite_record(), bank))
                     .first;
        }
        if (!it->second) {
            continue;
        }

        if (map.is_outdoor() && !wld_loaded) {
            if (auto found = data.load_wld_for(number)) {
                wld = std::move(found->first);
            }
            wld_loaded = true;
        }

        // Centred on the record (DOS 0x136f3f), outdoors never under the
        // ground: a lamp hangs (#45, #52).
        float base_y = -static_cast<float>(e.y) - *it->second / 2.0f;
        if (map.is_outdoor() && wld) {
            base_y = std::max(base_y, static_cast<float>(wld->height_at(e.x, e.z)));
        }
        out.push_back(FireSprite{e.sprite_index,
                                 Vec3{static_cast<float>(e.x), base_y,
                                      -static_cast<float>(e.z)},
                                 *it->second, e.file_offset});
    }
    return out;
}

std::optional<float> EmissiveLamps::sprite_height(const GameData& data,
                                                  int bank_no, int record,
                                                  const BankSource& bank) {
    const TextureBank* b = bank(bank_no);
    if (b == nullptr || b->records().empty()) {
        return std::nullopt;
    }

    const int last = static_cast<int>(b->records().size()) - 1;
    const int index = std::clamp(record, 0, last);
    const TextureRecord& r = b->records()[static_cast<std::size_t>(index)];
    if (r.is_empty()) {
        return std::nullopt;
    }

    int h = r.height;
    if (r.depth > 1) {
        if (const auto bytes = data.read_loose(texture_name(bank_no))) {
            for (const TextureRecord& frame :
                 TextureBank::parse_record_frames(*bytes, index)) {
                if (!frame.is_empty()) {
                    h = std::max(h, frame.height);
                }
            }
        }
    }

    return static_cast<float>(h) * SpriteRules::sprite_scale;
}

}  // namespace skynet::lights
