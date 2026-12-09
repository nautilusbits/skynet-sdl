#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): SoundFontMath and ArrayMath, plus the .NET
// semantics the C# code leans on (Math.Max, Math.Clamp, saturating casts), so
// the samples match the C# port's bit for bit where the C runtime does.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace skynet::audio::meltysynth {

/// MathF.PI.
constexpr float pi_f = 3.14159265f;
constexpr double pi_d = 3.14159265358979323846;
constexpr float half_pi = pi_f / 2;
constexpr float non_audible = 1.0e-3f;

/// Math.Max(float, float): NaN wins, +0 over -0.
inline float max_f(float a, float b) {
    if (a != b) {
        if (std::isnan(a)) {
            return a;
        }
        return b < a ? a : b;
    }
    return std::signbit(b) ? a : b;
}

/// Math.Clamp(float, min, max).
inline float clamp_f(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

/// (long)x as .NET 9+ converts: saturating, NaN to 0.
inline std::int64_t to_i64(double x) {
    constexpr double limit = 9223372036854775808.0;
    if (std::isnan(x)) {
        return 0;
    }
    if (x >= limit) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (x <= -limit) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return static_cast<std::int64_t>(x);
}

/// (int)x as .NET 9+ converts: saturating, NaN to 0.
inline int to_i32(double x) {
    if (std::isnan(x)) {
        return 0;
    }
    if (x >= 2147483647.0) {
        return std::numeric_limits<int>::max();
    }
    if (x <= -2147483648.0) {
        return std::numeric_limits<int>::min();
    }
    return static_cast<int>(x);
}

/// Unchecked C# int addition (wraps).
inline int add_wrap(int a, int b) {
    return static_cast<int>(static_cast<std::uint32_t>(a) +
                            static_cast<std::uint32_t>(b));
}

inline float timecents_to_seconds(float x) {
    return std::pow(2.0f, (1.0f / 1200.0f) * x);
}

inline float cents_to_hertz(float x) {
    return 8.176f * std::pow(2.0f, (1.0f / 1200.0f) * x);
}

inline float cents_to_factor(float x) {
    return std::pow(2.0f, (1.0f / 1200.0f) * x);
}

inline float db_to_linear(float x) { return std::pow(10.0f, 0.05f * x); }

inline float linear_to_db(float x) { return 20.0f * std::log10(x); }

inline float key_to_factor(int cents, int key) {
    return timecents_to_seconds(static_cast<float>(cents * (60 - key)));
}

/// exp(x), or 0 below the inaudible level (ln 0.001).
inline double exp_cutoff(double x) {
    static const double log_non_audible = std::log(1.0e-3);
    if (x < log_non_audible) {
        return 0.0;
    }
    return std::exp(x);
}

/// destination += a * x.
inline void multiply_add(float a, const float* x, float* destination,
                         std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        destination[i] += a * x[i];
    }
}

/// destination += a * x, a stepping by `step` per sample.
inline void multiply_add(float a, float step, const float* x,
                         float* destination, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        destination[i] += a * x[i];
        a += step;
    }
}

}  // namespace skynet::audio::meltysynth
