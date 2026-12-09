#pragma once

// Port of SkyNet.Edit/TerrainNoise.cs: seeded 2D value noise and its fractal
// sum, for the terrain generator and the noise brush. Integer hashing only (no
// random state), so a seed gives the same field on every machine and runtime.

namespace skynet::editor {

/// Seeded value noise and its fractal sum.
class TerrainNoise {
public:
    /// Smooth value noise at (x, y) in [-1, 1]; lattice points every 1.0.
    static double value(int seed, double x, double y);

    /// Fractal sum of `octaves` layers of value(), each `lacunarity` times
    /// finer and `persistence` times weaker, scaled back into [-1, 1].
    static double fractal(int seed, double x, double y, int octaves,
                          double persistence = 0.5, double lacunarity = 2.0);

private:
    /// A lattice point's value in [-1, 1].
    static double lattice(int seed, int x, int y);

    /// A 32-bit avalanche hash of (seed, x, y) (murmur3's finaliser).
    static unsigned int hash(int seed, int x, int y);

    static double fade(double t);
    static double lerp(double a, double b, double t);
};

}  // namespace skynet::editor
