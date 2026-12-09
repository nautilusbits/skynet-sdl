#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): SoundFont and what it parses into (sample
// headers, instruments, presets and their regions, RegionPair).
//
//   RIFF sfbk - LIST INFO (checked, dropped)
//             - LIST sdta (smpl: 16-bit samples; sm24 skipped)
//             - LIST pdta (phdr pbag pgen inst ibag igen shdr; pmod and imod
//                          dropped: MeltySynth has no modulators)
//
// Every read is bounds-checked: a bad file throws std::runtime_error where
// the C# reader throws, never reads past the buffer. Immutable once loaded,
// so synths on any thread may share one.

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace skynet::audio::meltysynth {

enum class Gen : int {
    StartAddressOffset = 0,
    EndAddressOffset = 1,
    StartLoopAddressOffset = 2,
    EndLoopAddressOffset = 3,
    StartAddressCoarseOffset = 4,
    ModulationLfoToPitch = 5,
    VibratoLfoToPitch = 6,
    ModulationEnvelopeToPitch = 7,
    InitialFilterCutoffFrequency = 8,
    InitialFilterQ = 9,
    ModulationLfoToFilterCutoffFrequency = 10,
    ModulationEnvelopeToFilterCutoffFrequency = 11,
    EndAddressCoarseOffset = 12,
    ModulationLfoToVolume = 13,
    ChorusEffectsSend = 15,
    ReverbEffectsSend = 16,
    Pan = 17,
    DelayModulationLfo = 21,
    FrequencyModulationLfo = 22,
    DelayVibratoLfo = 23,
    FrequencyVibratoLfo = 24,
    DelayModulationEnvelope = 25,
    AttackModulationEnvelope = 26,
    HoldModulationEnvelope = 27,
    DecayModulationEnvelope = 28,
    SustainModulationEnvelope = 29,
    ReleaseModulationEnvelope = 30,
    KeyNumberToModulationEnvelopeHold = 31,
    KeyNumberToModulationEnvelopeDecay = 32,
    DelayVolumeEnvelope = 33,
    AttackVolumeEnvelope = 34,
    HoldVolumeEnvelope = 35,
    DecayVolumeEnvelope = 36,
    SustainVolumeEnvelope = 37,
    ReleaseVolumeEnvelope = 38,
    KeyNumberToVolumeEnvelopeHold = 39,
    KeyNumberToVolumeEnvelopeDecay = 40,
    Instrument = 41,
    KeyRange = 43,
    VelocityRange = 44,
    StartLoopAddressCoarseOffset = 45,
    KeyNumber = 46,
    Velocity = 47,
    InitialAttenuation = 48,
    EndLoopAddressCoarseOffset = 50,
    CoarseTune = 51,
    FineTune = 52,
    SampleId = 53,
    SampleModes = 54,
    ScaleTuning = 56,
    ExclusiveClass = 57,
    OverridingRootKey = 58,
};

/// Generator slots a region keeps (MeltySynth's 61).
constexpr int gen_count = 61;

enum class LoopMode { NoLoop = 0, Continuous = 1, LoopUntilNoteOff = 3 };

struct SampleHeader {
    int start = 0;
    int end = 0;
    int start_loop = 0;
    int end_loop = 0;
    int sample_rate = 0;
    std::uint8_t original_pitch = 0;
    std::int8_t pitch_correction = 0;
};

/// A region's generator values (raw shorts, as the file has them).
class Generators {
public:
    std::int16_t operator[](Gen g) const {
        return gs_[static_cast<std::size_t>(g)];
    }
    void set(Gen g, std::int16_t v) { gs_[static_cast<std::size_t>(g)] = v; }
    /// A file's generator; unknown types are ignored.
    void apply(std::uint16_t type, std::uint16_t value);
    bool contains(int key, int velocity) const;

private:
    std::array<std::int16_t, gen_count> gs_{};
};

class InstrumentRegion {
public:
    InstrumentRegion(const Generators& gs, const SampleHeader& sample)
        : gs_(gs), sample_(&sample) {}
    /// MeltySynth's defaults before a zone's generators.
    static Generators defaults();

    int gen(Gen g) const { return gs_[g]; }
    bool contains(int key, int velocity) const {
        return gs_.contains(key, velocity);
    }
    const SampleHeader& sample() const { return *sample_; }

    int sample_start() const;
    int sample_end() const;
    int sample_start_loop() const;
    int sample_end_loop() const;
    /// The raw mode; loop_mode() maps 2 to no loop.
    int sample_modes() const { return gs_[Gen::SampleModes]; }
    LoopMode loop_mode() const;
    int exclusive_class() const { return gs_[Gen::ExclusiveClass]; }
    int root_key() const;

private:
    int offset(Gen coarse, Gen fine) const;

    Generators gs_;
    const SampleHeader* sample_;
};

class Instrument {
public:
    explicit Instrument(std::vector<InstrumentRegion> regions)
        : regions_(std::move(regions)) {}
    const std::vector<InstrumentRegion>& regions() const { return regions_; }

private:
    std::vector<InstrumentRegion> regions_;
};

class PresetRegion {
public:
    PresetRegion(const Generators& gs, const Instrument& instrument)
        : gs_(gs), instrument_(&instrument) {}
    /// MeltySynth's defaults before a zone's generators.
    static Generators defaults();

    int gen(Gen g) const { return gs_[g]; }
    bool contains(int key, int velocity) const {
        return gs_.contains(key, velocity);
    }
    const Instrument& instrument() const { return *instrument_; }

private:
    Generators gs_;
    const Instrument* instrument_;
};

class Preset {
public:
    Preset(int patch, int bank, std::vector<PresetRegion> regions)
        : patch_(patch), bank_(bank), regions_(std::move(regions)) {}
    int patch_number() const { return patch_; }
    int bank_number() const { return bank_; }
    const std::vector<PresetRegion>& regions() const { return regions_; }

private:
    int patch_;
    int bank_;
    std::vector<PresetRegion> regions_;
};

/// A preset region over an instrument region: what a voice plays.
class RegionPair {
public:
    RegionPair(const PresetRegion& preset, const InstrumentRegion& instrument)
        : preset_(&preset), instrument_(&instrument) {}

    const InstrumentRegion& instrument() const { return *instrument_; }

    int sum(Gen g) const { return instrument_->gen(g) + preset_->gen(g); }
    float tenth(Gen g) const { return 0.1f * static_cast<float>(sum(g)); }
    /// tenth() of the sum held to [lo, hi], bounds no real font reaches.
    float tenth_in(Gen g, int lo, int hi) const;
    float seconds(Gen g) const;
    float hertz(Gen g) const;

    int fine_tune() const;
    int exclusive_class() const { return instrument_->exclusive_class(); }

private:
    const PresetRegion* preset_;
    const InstrumentRegion* instrument_;
};

class SoundFont {
public:
    /// Reads a .sf2 (not SF3); throws std::runtime_error when it does not.
    SoundFont(const std::uint8_t* data, std::size_t size);
    SoundFont(const SoundFont&) = delete;
    SoundFont& operator=(const SoundFont&) = delete;

    const std::vector<std::int16_t>& wave_data() const { return wave_; }
    const std::vector<Preset>& presets() const { return presets_; }

private:
    void check_pairs() const;
    void check_samples() const;
    void check_regions() const;

    std::vector<std::int16_t> wave_;
    std::vector<SampleHeader> samples_;
    std::vector<Instrument> instruments_;
    std::vector<Preset> presets_;
};

}  // namespace skynet::audio::meltysynth
