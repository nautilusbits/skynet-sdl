#include "editor/terrain_mode_brush.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "world/terrain.h"

namespace skynet::editor {

TerrainTool SculptBrush::effective(bool shift) const {
    switch (tool) {
        case TerrainTool::Raise:
            return shift ? TerrainTool::Lower : TerrainTool::Raise;
        case TerrainTool::Lower:
            return shift ? TerrainTool::Raise : TerrainTool::Lower;
        default:
            return tool;
    }
}

void SculptBrush::grow() {
    radius = std::clamp(radius * radius_step, min_radius, max_radius);
}

void SculptBrush::shrink() {
    radius = std::clamp(radius / radius_step, min_radius, max_radius);
}

void SculptBrush::frame(TerrainModel& model, const BrushInput& input,
                        float dt) {
    const bool pressed = input.left && !was_down_;
    was_down_ = input.left;

    // Released: the stroke ends (its dabs are one undo step).
    if (!input.left) {
        end(model);
        picking_ = false;
        return;
    }

    if (pressed && input.ctrl) {
        picking_ = true;
        pick(model, input.hit);
        return;
    }

    if (picking_ || !input.hit.has_value()) {
        return;
    }

    // A stroke starts only where the press met the terrain.
    if (pressed) {
        stroking_ = true;
        ++seed_;
        model.begin_stroke(label(tool));
    }

    // Turn acts once per press, not every frame held.
    if (stroking_ && (pressed || tool != TerrainTool::Turn)) {
        model.dab(dab(effective(input.shift), *input.hit, dt));
    }
}

void SculptBrush::end(TerrainModel& model) {
    if (!stroking_) {
        return;
    }

    stroking_ = false;
    model.end_stroke();
}

std::string SculptBrush::label(TerrainTool tool) {
    switch (tool) {
        case TerrainTool::Raise: return "Sculpt Raise";
        case TerrainTool::Lower: return "Sculpt Lower";
        case TerrainTool::Smooth: return "Sculpt Smooth";
        case TerrainTool::Flatten: return "Sculpt Flatten";
        case TerrainTool::Noise: return "Sculpt Noise";
        case TerrainTool::Paint: return "Terrain Paint";
        case TerrainTool::Turn: return "Terrain Turn";
    }
    return "Sculpt Raise";
}

BrushDab SculptBrush::dab(TerrainTool dab_tool, const Vec3& hit, float dt) {
    float amount = 0.0f;
    switch (dab_tool) {
        case TerrainTool::Raise:
        case TerrainTool::Lower:
        case TerrainTool::Noise:
            amount = strength * sculpt_rate * dt;
            break;
        case TerrainTool::Smooth:
        case TerrainTool::Flatten:
            amount = std::min(1.0f, strength * blend_rate * dt);
            break;
        default:
            amount = 1.0f;
            break;
    }
    return BrushDab{dab_tool, Vec2{hit.x, hit.z}, radius, falloff, amount,
                    target, tile, seed_};
}

void SculptBrush::pick(TerrainModel& model,
                       const std::optional<Vec3>& hit) {
    if (!hit.has_value()) {
        return;
    }

    if (tool == TerrainTool::Flatten) {
        target = BrushMath::height_at(model, hit->x, hit->z);
        return;
    }

    if (tool == TerrainTool::Paint) {
        const std::pair<int, int> cell =
            BrushMath::cell_at(model, hit->x, hit->z);
        if (cell.first >= 0) {
            tile = model.tile(cell.first, cell.second);
        }
    }
}

float BrushMath::half_weight(float radius, BrushFalloff falloff) {
    TerrainBrush brush;
    brush.radius = radius;
    brush.falloff = falloff;
    float lo = 0.0f;
    float hi = radius;
    for (int i = 0; i < 24; ++i) {
        const float mid = (lo + hi) / 2.0f;
        if (brush.weight(mid) >= 0.5) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    return lo;
}

Vec3 BrushMath::world(int col, int row, float h) {
    return Vec3{col * cell_size, h, row * cell_size - z_origin};
}

std::pair<int, int> BrushMath::cell_at(TerrainModel& model, float x,
                                        float z) {
    const float u = x / cell_size;
    const float v = (z + z_origin) / cell_size;
    const int cells = model.corners() - 1;
    if (u < 0.0f || v < 0.0f || u >= cells || v >= cells) {
        return {-1, -1};
    }

    return {static_cast<int>(u), static_cast<int>(v)};
}

float BrushMath::height_at(TerrainModel& model, float x, float z) {
    const int cells = model.corners() - 1;
    if (cells <= 0) {
        return 0.0f;
    }

    const float u =
        std::clamp(x / cell_size, 0.0f, cells - 1e-3f);
    const float v = std::clamp((z + z_origin) / cell_size, 0.0f,
                               cells - 1e-3f);
    const int col = static_cast<int>(u);
    const int row = static_cast<int>(v);
    const float fu = u - col;
    const float fv = v - row;
    const float nw = model.height(col, row);
    const float ne = model.height(col + 1, row);
    const float se = model.height(col + 1, row + 1);
    const float sw = model.height(col, row + 1);
    // NW-SE: NE triangle (NW, NE, SE) where fu >= fv, else SW (NW, SE, SW).
    return fu >= fv ? nw + (ne - nw) * fu + (se - ne) * fv
                    : nw + (sw - nw) * fv + (se - sw) * fu;
}

std::optional<Vec3> BrushMath::raycast(TerrainModel& model,
                                        const Vec3& origin,
                                        const Vec3& direction) {
    const int cells = model.corners() - 1;
    if (cells <= 0) {
        return std::nullopt;
    }

    const float u = origin.x / cell_size;
    const float v = (origin.z + z_origin) / cell_size;
    const float du = direction.x / cell_size;
    const float dv = direction.z / cell_size;

    // Clip the ray's ground track to the field: [t0, t1] in ray units.
    float t0 = 0.0f;
    float t1 = std::numeric_limits<float>::max();
    if (!clip(u, du, cells, t0, t1) || !clip(v, dv, cells, t0, t1)) {
        return std::nullopt;
    }

    const float su = u + du * t0;
    const float sv = v + dv * t0;
    int col = std::clamp(static_cast<int>(su), 0, cells - 1);
    int row = std::clamp(static_cast<int>(sv), 0, cells - 1);
    const int step_c = du > 0.0f ? 1 : (du < 0.0f ? -1 : 0);
    const int step_r = dv > 0.0f ? 1 : (dv < 0.0f ? -1 : 0);
    float t_c = du > 0.0f
                    ? (col + 1 - u) / du
                    : du < 0.0f ? (col - u) / du
                                : std::numeric_limits<float>::max();
    float t_r = dv > 0.0f
                    ? (row + 1 - v) / dv
                    : dv < 0.0f ? (row - v) / dv
                                : std::numeric_limits<float>::max();
    const float dt_c = du != 0.0f
                           ? std::abs(1.0f / du)
                           : std::numeric_limits<float>::max();
    const float dt_r = dv != 0.0f
                           ? std::abs(1.0f / dv)
                           : std::numeric_limits<float>::max();
    while (col >= 0 && row >= 0 && col < cells && row < cells) {
        if (const std::optional<float> t =
                hit_cell(model, col, row, origin, direction);
            t.has_value()) {
            return origin + direction * *t;
        }

        if (std::min(t_c, t_r) > t1) {
            return std::nullopt;
        }

        if (t_c < t_r) {
            col += step_c;
            t_c += dt_c;
        } else {
            row += step_r;
            t_r += dt_r;
        }
    }

    return std::nullopt;
}

std::vector<int> BrushMath::chunks(const GridRect& rect, int corners) {
    const int size = Terrain::chunk_cells;
    const int across = chunks_across(corners);
    const int c0 = std::max(rect.col, 0) / size;
    const int r0 = std::max(rect.row, 0) / size;
    const int c1 =
        std::min((rect.end_col() - 1) / size, across - 1);
    const int r1 =
        std::min((rect.end_row() - 1) / size, across - 1);
    std::vector<int> result;
    for (int cz = r0; cz <= r1; ++cz) {
        for (int cx = c0; cx <= c1; ++cx) {
            result.push_back(cz * across + cx);
        }
    }
    return result;
}

int BrushMath::chunks_across(int corners) {
    return (corners - 1 + Terrain::chunk_cells - 1) /
           Terrain::chunk_cells;
}

bool BrushMath::clip(float p, float d, int cells, float& t0, float& t1) {
    if (std::abs(d) < epsilon) {
        return p >= 0.0f && p <= cells;
    }

    const float a = (0.0f - p) / d;
    const float b = (cells - p) / d;
    const float next_t0 = std::max(t0, std::min(a, b));
    const float next_t1 = std::min(t1, std::max(a, b));
    t0 = next_t0;
    t1 = next_t1;
    return t0 <= t1;
}

std::optional<float> BrushMath::hit_cell(TerrainModel& model, int col,
                                          int row, const Vec3& origin,
                                          const Vec3& direction) {
    const Vec3 nw = world(col, row, model.height(col, row));
    const Vec3 ne = world(col + 1, row, model.height(col + 1, row));
    const Vec3 se =
        world(col + 1, row + 1, model.height(col + 1, row + 1));
    const Vec3 sw = world(col, row + 1, model.height(col, row + 1));
    const std::optional<float> a =
        triangle(origin, direction, nw, ne, se);
    const std::optional<float> b =
        triangle(origin, direction, nw, se, sw);
    return a.has_value() && (!b.has_value() || *a <= *b) ? a : b;
}

std::optional<float> BrushMath::triangle(const Vec3& origin,
                                          const Vec3& direction,
                                          const Vec3& a, const Vec3& b,
                                          const Vec3& c) {
    const Vec3 e1 = b - a;
    const Vec3 e2 = c - a;
    const Vec3 p = retroeng::cross(direction, e2);
    const float det = retroeng::dot(e1, p);
    if (std::abs(det) < epsilon) {
        return std::nullopt;
    }

    const Vec3 s = origin - a;
    const float bu = retroeng::dot(s, p) / det;
    if (bu < 0.0f || bu > 1.0f) {
        return std::nullopt;
    }

    const Vec3 q = retroeng::cross(s, e1);
    const float bv = retroeng::dot(direction, q) / det;
    if (bv < 0.0f || bu + bv > 1.0f) {
        return std::nullopt;
    }

    const float t = retroeng::dot(e2, q) / det;
    return t >= 0.0f ? std::optional<float>(t) : std::nullopt;
}

}  // namespace skynet::editor
