#include "audio/instruments.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "audio/pcg.h"

namespace skynet::audio {

namespace {

constexpr double tau = 6.283185307179586476925286766559;

/// Through 16-bit PCM and back, as the Godot port's samples are stored.
float pcm16(double v) {
    const int scaled = static_cast<int>(std::clamp(v, -1.0, 1.0) * 32767.0);
    const auto pcm = static_cast<std::int16_t>(scaled);
    return static_cast<float>(pcm) / 32768.0f;
}

}  // namespace

ToneSpec Instruments::family(int program) {
    const int group = program / 8;
    switch (group) {
        case 0:
            return ToneSpec{{{1, 1.0}, {2, 0.55}, {3, 0.3}, {4, 0.15},
                             {5, 0.08}, {6, 0.05}},
                            0.004, 1.4, 0.0, 0.25, 0.0};
        case 1:
            return ToneSpec{{{1, 1.0}, {3, 0.35}, {4, 0.3}, {6, 0.12}},
                            0.002, 1.1, 0.0, 0.3, -2.0};
        case 2:
            return ToneSpec{{{1, 1.0}, {2, 0.8}, {3, 0.5}, {4, 0.6},
                             {6, 0.3}, {8, 0.4}},
                            0.01, 0.2, 0.9, 0.08, -3.0};
        case 3:
            if (program >= 29) {
                return ToneSpec{{{1, 1.0}, {2, 0.7}, {3, 0.6}, {4, 0.5},
                                 {5, 0.4}, {6, 0.3}, {7, 0.25}},
                                0.004, 1.2, 0.35, 0.15, -3.0, 2.5};
            }
            return ToneSpec{{{1, 1.0}, {2, 0.6}, {3, 0.4}, {4, 0.3},
                             {5, 0.2}, {6, 0.12}},
                            0.003, 0.9, 0.0, 0.2, -1.0};
        case 4:
            return ToneSpec{{{1, 1.0}, {2, 0.5}, {3, 0.3}, {4, 0.12}},
                            0.004, 0.5, 0.45, 0.12, 1.0};
        case 5:
        case 6:
            return ToneSpec{{{1, 1.0}, {2, 0.5}, {3, 0.33}, {4, 0.25},
                             {5, 0.2}, {6, 0.17}, {7, 0.14}, {8, 0.12}},
                            0.12, 0.3, 0.85, 0.4, -4.0};
        case 7:
            return ToneSpec{{{1, 1.0}, {2, 0.6}, {3, 0.5}, {4, 0.4},
                             {5, 0.35}, {6, 0.3}, {7, 0.25}, {8, 0.2},
                             {9, 0.15}, {10, 0.12}},
                            0.04, 0.25, 0.8, 0.18, -3.0};
        case 8:
            return ToneSpec{{{1, 1.0}, {3, 0.4}, {5, 0.25}, {7, 0.15},
                             {9, 0.08}},
                            0.04, 0.2, 0.85, 0.15, -3.0};
        case 9:
            return ToneSpec{{{1, 1.0}, {2, 0.15}, {3, 0.06}},
                            0.05, 0.2, 0.85, 0.2, -1.0};
        case 10:
            if (program == 80 || program == 84 || program == 87) {
                return ToneSpec{{{1, 1.0}, {3, 0.33}, {5, 0.2}, {7, 0.14},
                                 {9, 0.11}, {11, 0.09}},
                                0.008, 0.2, 0.85, 0.1, -4.0};
            }
            return ToneSpec{{{1, 1.0}, {2, 0.5}, {3, 0.33}, {4, 0.25},
                             {5, 0.2}, {6, 0.17}, {7, 0.14}, {8, 0.12},
                             {9, 0.11}},
                            0.008, 0.2, 0.85, 0.1, -4.0};
        case 11:
            return ToneSpec{{{1, 1.0}, {2, 0.4}, {3, 0.25}, {4, 0.15},
                             {5, 0.1}, {6, 0.06}},
                            0.35, 0.4, 0.9, 0.7, -5.0};
        case 12:
            return ToneSpec{{{1, 1.0}, {2, 0.3}, {3, 0.2}},
                            0.2, 0.4, 0.8, 0.5, -5.0};
        case 13:
            return ToneSpec{{{1, 1.0}, {2, 0.5}, {3, 0.4}, {5, 0.2}},
                            0.003, 0.8, 0.0, 0.2, -1.0};
        case 14:
            return ToneSpec{{{1, 1.0}, {2, 0.4}, {3, 0.3}, {4, 0.2}},
                            0.002, 0.45, 0.0, 0.15, -1.0};
        default:
            return ToneSpec{{}, 0.005, 0.6, 0.0, 0.3, -6.0, 0.0, true};
    }
}

DrumSpec Instruments::drum(int note) {
    switch (note) {
        case 35:
        case 36:
            return DrumSpec{36, DrumKind::Kick, 2.0};
        case 37:
            return DrumSpec{37, DrumKind::Hit, -6.0, 0.04};
        case 38:
        case 40:
            return DrumSpec{38, DrumKind::Snare, 0.0};
        case 39:
            return DrumSpec{39, DrumKind::Clap, -3.0};
        case 41:
        case 43:
            return DrumSpec{41, DrumKind::Tom, 0.0, 0.3, 90.0};
        case 45:
        case 47:
            return DrumSpec{45, DrumKind::Tom, 0.0, 0.3, 130.0};
        case 48:
        case 50:
            return DrumSpec{48, DrumKind::Tom, 0.0, 0.3, 180.0};
        case 42:
        case 44:
            return DrumSpec{42, DrumKind::Hat, -8.0, 0.07};
        case 46:
            return DrumSpec{46, DrumKind::Hat, -8.0, 0.35};
        case 49:
        case 52:
        case 55:
        case 57:
            return DrumSpec{49, DrumKind::Cymbal, -8.0, 1.2};
        case 51:
        case 59:
            return DrumSpec{51, DrumKind::Cymbal, -10.0, 0.5};
        case 53:
            return DrumSpec{53, DrumKind::Bell, -8.0};
        case 54:
            return DrumSpec{54, DrumKind::Hat, -10.0, 0.2};
        case 56:
            return DrumSpec{56, DrumKind::Cowbell, -6.0};
        default:
            return DrumSpec{60, DrumKind::Hit, -8.0, 0.15};
    }
}

Instrument Instruments::build_program(int program) {
    const ToneSpec spec = family(std::clamp(program, 0, 127));
    std::pair<std::vector<float>, int> tone = build_tone(spec);
    Instrument instrument;
    instrument.samples = std::move(tone.first);
    instrument.loop_begin = tone.second;
    instrument.hz = loop_hz();
    instrument.fixed = false;
    instrument.release = spec.release;
    instrument.gain_db = spec.gain_db;
    return instrument;
}

Instrument Instruments::build_drum(int note) {
    const DrumSpec spec = drum(note);
    Instrument instrument;
    instrument.samples = build_drum_samples(spec);
    instrument.loop_begin = -1;
    instrument.hz = 1;
    instrument.fixed = true;
    instrument.release = 0.05;
    instrument.gain_db = spec.gain_db;
    return instrument;
}

std::pair<std::vector<float>, int> Instruments::build_tone(
    const ToneSpec& spec) {
    const double a = spec.attack;
    const double d = spec.decay;
    const double sustain = spec.sustain;
    const double total = sustain > 0 ? a + d + 0.25 : a + d + 0.05;
    int n = static_cast<int>(total * rate);
    if (sustain > 0) {
        n = std::max(n, static_cast<int>((a + d) * rate) + loop_length);
    }

    const double hz = loop_hz();
    std::vector<float> buf(static_cast<std::size_t>(n));
    Pcg32 rng(1234);
    double norm = 0.0;
    for (const auto& harmonic : spec.harmonics) {
        norm += harmonic.second;
    }

    if (norm <= 0) {
        norm = 1;
    }

    for (int i = 0; i < n; i++) {
        const double t = static_cast<double>(i) / rate;
        double s = 0.0;
        if (spec.noise) {
            s = rng.next_range(-1, 1);
        } else {
            for (const auto& harmonic : spec.harmonics) {
                s += harmonic.second *
                     std::sin(tau * hz * harmonic.first * t);
            }

            s /= norm;
        }

        if (spec.clip > 0) {
            s = std::tanh(s * spec.clip) / std::tanh(spec.clip);
        }

        double env;
        if (t < a) {
            env = t / a;
        } else if (sustain > 0) {
            env = sustain + (1 - sustain) *
                                std::exp(-(t - a) / std::max(d * 0.35, 0.001));
        } else {
            env = std::exp(-(t - a) * 4 / std::max(d, 0.001));
            if (t > a + d) {
                env *= std::max(0.0, 1 - (t - a - d) / 0.05);
            }
        }

        buf[static_cast<std::size_t>(i)] = pcm16(s * env * 0.8);
    }

    return {std::move(buf), sustain > 0 ? n - loop_length : -1};
}

std::vector<float> Instruments::build_drum_samples(const DrumSpec& spec) {
    double len;
    switch (spec.kind) {
        case DrumKind::Kick:
            len = 0.4;
            break;
        case DrumKind::Snare:
            len = 0.25;
            break;
        case DrumKind::Clap:
            len = 0.3;
            break;
        case DrumKind::Tom:
            len = 0.45;
            break;
        case DrumKind::Bell:
            len = 0.6;
            break;
        case DrumKind::Cowbell:
            len = 0.3;
            break;
        default:
            len = spec.length;
            break;
    }

    const int n = static_cast<int>(len * rate);
    std::vector<float> buf(static_cast<std::size_t>(n));
    Pcg32 rng(99);
    double prev = 0.0;
    for (int i = 0; i < n; i++) {
        const double t = static_cast<double>(i) / rate;
        const double u = t / len;
        double s;
        switch (spec.kind) {
            case DrumKind::Kick: {
                const double f = 45 + 130 * std::exp(-t * 18);
                s = std::tanh(std::sin(tau * f * t) * std::exp(-t * 9) * 1.8);
                break;
            }
            case DrumKind::Snare:
                s = rng.next_range(-1, 1) * std::exp(-t * 16) * 0.8 +
                    std::sin(tau * 190 * t) * std::exp(-t * 30) * 0.5;
                break;
            case DrumKind::Clap: {
                const double nz = rng.next_range(-1, 1);
                double burst = 0.0;
                for (int k = 0; k < 3; k++) {
                    const double tk = t - k * 0.011;
                    if (tk >= 0) {
                        burst = std::max(burst, std::exp(-tk * 60));
                    }
                }

                s = nz * (burst * 0.7 + std::exp(-t * 12) * 0.5);
                break;
            }
            case DrumKind::Tom: {
                const double f = spec.hz * (1 + 0.8 * std::exp(-t * 20));
                s = std::sin(tau * f * t) * std::exp(-t * 7);
                break;
            }
            case DrumKind::Hat: {
                const double nz = rng.next_range(-1, 1);
                const double hp = nz - prev;
                prev = nz;
                s = hp * std::exp(-t * (6 / len)) * 0.7;
                break;
            }
            case DrumKind::Cymbal: {
                const double nz = rng.next_range(-1, 1);
                const double hp = nz - prev * 0.6;
                prev = nz;
                s = hp * std::exp(-t * (4 / len)) * 0.6;
                break;
            }
            case DrumKind::Bell:
                s = (std::sin(tau * 1180 * t) + 0.5 * std::sin(tau * 1760 * t) +
                     0.3 * std::sin(tau * 2600 * t)) /
                    1.8 * std::exp(-t * 5);
                break;
            case DrumKind::Cowbell:
                s = std::tanh((std::sin(tau * 560 * t) +
                               std::sin(tau * 845 * t)) *
                              0.5 * std::exp(-t * 12) * 2);
                break;
            default:
                s = rng.next_range(-1, 1) * std::exp(-t * (5 / len));
                break;
        }

        if (u > 0.9) {
            s *= (1 - u) / 0.1;
        }

        buf[static_cast<std::size_t>(i)] = pcm16(std::clamp(s * 0.85, -1.0, 1.0));
    }

    return buf;
}

}  // namespace skynet::audio
