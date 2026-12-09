#pragma once

// The deterministic noise source of the procedural sounds: PCG32 (XSH RR), the
// generator family Godot's RandomNumberGenerator uses. The C# port draws
// from System.Random instead, so the samples are deterministic but not the C# build's.

#include <cstdint>

namespace skynet::audio {

class Pcg32 {
public:
    static constexpr std::uint64_t multiplier = 6364136223846793005ULL;
    static constexpr std::uint64_t increment = 1442695040888963407ULL;

    explicit Pcg32(std::uint64_t seed)
        : state_((seed + increment) * multiplier + increment) {}

    std::uint32_t next() {
        const std::uint64_t old = state_;
        state_ = old * multiplier + increment;
        const auto xorshifted =
            static_cast<std::uint32_t>(((old >> 18) ^ old) >> 27);
        const int rot = static_cast<int>(old >> 59);
        return (xorshifted >> rot) | (xorshifted << (-rot & 31));
    }

    /// Uniform in [0, 1).
    double next_double() {
        return static_cast<double>(next()) / 4294967296.0;
    }

    double next_range(double from, double to) {
        return from + next_double() * (to - from);
    }

    /// Uniform in [0, bound); 0 for a bound of 0 or less.
    int next_int(int bound) {
        return bound > 0 ? static_cast<int>(next() %
                                            static_cast<std::uint32_t>(bound))
                         : 0;
    }

    std::uint64_t state() const { return state_; }

private:
    std::uint64_t state_;
};

}  // namespace skynet::audio
