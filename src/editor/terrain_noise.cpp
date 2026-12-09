#include "editor/terrain_noise.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace skynet::editor {

double TerrainNoise::value(int seed, double x, double y) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const double u = fade(x - x0);
    const double v = fade(y - y0);
    const double a = lerp(lattice(seed, x0, y0), lattice(seed, x0 + 1, y0), u);
    const double b =
        lerp(lattice(seed, x0, y0 + 1), lattice(seed, x0 + 1, y0 + 1), u);
    return lerp(a, b, v);
}

double TerrainNoise::fractal(int seed, double x, double y, int octaves,
                             double persistence, double lacunarity) {
    double sum = 0.0;
    double amplitude = 1.0;
    double total = 0.0;
    double frequency = 1.0;
    const int layers = std::max(octaves, 1);
    for (int o = 0; o < layers; ++o) {
        const int layer_seed = static_cast<int>(
            static_cast<std::uint32_t>(seed) +
            static_cast<std::uint32_t>(o) * 1013u);
        sum += value(layer_seed, x * frequency, y * frequency) * amplitude;
        total += amplitude;
        amplitude *= persistence;
        frequency *= lacunarity;
    }
    return sum / total;
}

double TerrainNoise::lattice(int seed, int x, int y) {
    return static_cast<double>(hash(seed, x, y)) /
               static_cast<double>(0xFFFFFFFFu) * 2.0 -
           1.0;
}

unsigned int TerrainNoise::hash(int seed, int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(seed) * 0x9E3779B1u ^
                      static_cast<std::uint32_t>(x) * 0x85EBCA77u ^
                      static_cast<std::uint32_t>(y) * 0xC2B2AE3Du;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
}

double TerrainNoise::fade(double t) { return t * t * (3.0 - 2.0 * t); }

double TerrainNoise::lerp(double a, double b, double t) {
    return a + (b - a) * t;
}

}  // namespace skynet::editor
