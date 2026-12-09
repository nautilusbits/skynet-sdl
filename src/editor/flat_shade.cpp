#include "editor/flat_shade.h"

#include <algorithm>
#include <cmath>

namespace skynet::editor {

using retroeng::Vec3;
using retroeng::render::Vertex;

namespace {

constexpr float full_byte = 255.0f;

}  // namespace

float FlatShade::level(const Vec3& normal, Facing facing) {
    const float length = normal.length();
    if (!(length > 0.0f)) {
        return ambient;
    }

    const float lit = retroeng::dot(normal / length, light.normalized());
    const float amount =
        facing == Facing::EitherSide ? std::abs(lit) : std::max(lit, 0.0f);
    return ambient + (1.0f - ambient) * std::min(amount, 1.0f);
}

std::uint32_t FlatShade::colour(float level) {
    const float clamped = std::clamp(level, 0.0f, 1.0f);
    const auto grey =
        static_cast<std::uint8_t>(std::lround(clamped * full_byte));
    return Vertex::rgba(grey, grey, grey, 0xFF);
}

std::vector<Vertex> FlatShade::faces(
    const std::vector<Vertex>& vertices,
    const std::vector<std::uint32_t>& indices) {
    std::vector<Vertex> out;
    out.reserve(indices.size());
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        if (indices[i] >= vertices.size() ||
            indices[i + 1] >= vertices.size() ||
            indices[i + 2] >= vertices.size()) {
            continue;
        }

        const Vec3& a = vertices[indices[i]].position;
        const Vec3& b = vertices[indices[i + 1]].position;
        const Vec3& c = vertices[indices[i + 2]].position;
        const std::uint32_t shade =
            colour(level(retroeng::cross(b - a, c - a)));
        for (const Vec3& corner : {a, b, c}) {
            out.push_back(Vertex{corner, retroeng::Vec2{}, shade});
        }
    }
    return out;
}

void FlatShade::smooth(std::vector<Vertex>& vertices) {
    for (Vertex& v : vertices) {
        const Vec3 normal =
            v.normal != 0 ? Vertex::unpack_normal(v.normal) : Vec3::unit_y();
        v.colour = colour(level(normal, Facing::FrontOnly));
    }
}

}  // namespace skynet::editor
