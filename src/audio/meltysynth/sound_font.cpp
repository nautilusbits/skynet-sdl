// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): SoundFont, SoundFontInfo, SoundFontSampleData,
// SoundFontParameters and the chunk readers (PresetInfo, InstrumentInfo,
// ZoneInfo, Zone, Generator, SampleHeader), the regions and RegionPair.
//
// The C# reader throws (EndOfStream, a bad array range) where this one
// checks: every read stays in the buffer, every zone and id in its list.

#include "audio/meltysynth/sound_font.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "audio/meltysynth/sf_math.h"

namespace skynet::audio::meltysynth {

namespace {

constexpr int preset_record = 38;
constexpr int instrument_record = 22;
constexpr int bag_record = 4;
constexpr int generator_record = 4;
constexpr int modulator_record = 10;
constexpr int sample_record = 46;
constexpr int sample_name = 20;
/// Samples kept past every sample's end so a read one past it is safe.
constexpr int sample_guard = 4;
constexpr int default_cutoff = 13500;
constexpr int instant = -12000;
constexpr int full_range = 0x7F00;
constexpr int unset = -1;
constexpr int default_scale_tuning = 100;
constexpr int coarse_unit = 32768;
/// Preset region x instrument region pairs one preset may hold (a GM
/// bank's biggest has some 1 000): each is a loop step of its note-ons.
constexpr std::int64_t max_preset_pairs = std::int64_t{1} << 16;
/// Records a pdta list may hold: SF2 indexes them with a WORD, plus the
/// terminator.
constexpr int max_records = 65536 + 1;

[[noreturn]] void fail(const std::string& what) {
    throw std::runtime_error("SoundFont: " + what);
}

/// Little-endian reads over the file, each one bounds-checked.
class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size)
        : data_(data), size_(size) {}

    std::int64_t pos() const { return static_cast<std::int64_t>(pos_); }
    std::int64_t remaining() const {
        return static_cast<std::int64_t>(size_ - pos_);
    }

    const std::uint8_t* take(std::int64_t count) {
        if (count < 0 || static_cast<std::uint64_t>(count) > size_ - pos_) {
            fail("unexpected end of file");
        }
        const std::uint8_t* at = data_ + pos_;
        pos_ += static_cast<std::size_t>(count);
        return at;
    }

    void skip(std::int64_t count) { take(count); }

    bool four_cc(const char* id) {
        return std::memcmp(take(4), id, 4) == 0;
    }

    std::string four_cc() {
        const std::uint8_t* at = take(4);
        return std::string(reinterpret_cast<const char*>(at), 4);
    }

    std::uint8_t u8() { return *take(1); }
    std::int8_t i8() { return static_cast<std::int8_t>(u8()); }

    std::uint16_t u16() {
        const std::uint8_t* at = take(2);
        return static_cast<std::uint16_t>(at[0] | (at[1] << 8));
    }

    std::int32_t i32() {
        const std::uint8_t* at = take(4);
        const std::uint32_t v = static_cast<std::uint32_t>(at[0]) |
                                (static_cast<std::uint32_t>(at[1]) << 8) |
                                (static_cast<std::uint32_t>(at[2]) << 16) |
                                (static_cast<std::uint32_t>(at[3]) << 24);
        return static_cast<std::int32_t>(v);
    }

    /// A LIST of `type`: the position its body ends at.
    std::int64_t list(const char* type) {
        if (!four_cc("LIST")) {
            fail("the LIST chunk was not found");
        }
        std::int64_t end = i32();
        end += pos();
        if (!four_cc(type)) {
            fail(std::string("the LIST chunk is not '") + type + "'");
        }
        return end;
    }

    /// The next sub-chunk of a list ending at `end`: refused when its size
    /// runs past the file or the list, before anything is sized from it.
    std::pair<std::string, std::int32_t> sub_chunk(std::int64_t end) {
        std::string id = four_cc();
        const std::int32_t size = i32();
        if (size < 0 || size > remaining()) {
            fail("a chunk runs past the file");
        }
        if (pos() + size > end) {
            fail("a chunk runs past its list");
        }
        return {std::move(id), size};
    }

    /// Checks a sub-chunk was read to its end, `start + size`.
    void ended(std::int64_t start, std::int32_t size) const {
        if (pos() != start + size) {
            fail("a chunk's size does not match its records");
        }
    }

private:
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_ = 0;
};

/// Records in a chunk of `size` bytes, `record` bytes each; throws when it
/// does not divide or (with the terminator dropped) would be negative.
int record_count(int size, int record, const char* what) {
    if (size % record != 0 || size / record < 0) {
        fail(std::string("the ") + what + " list is invalid");
    }
    if (size / record > max_records) {
        fail("too many records");
    }
    return size / record;
}

struct Generator {
    std::uint16_t type = 0;
    std::uint16_t value = 0;
};

struct ZoneInfo {
    int generator_index = 0;
    int generator_count = 0;
};

/// A zone's generators, a slice of the chunk's list.
struct Zone {
    const Generator* first = nullptr;
    int count = 0;
};

struct PresetInfo {
    int patch = 0;
    int bank = 0;
    int zone_start = 0;
    int zone_end = 0;
};

struct InstrumentInfo {
    int zone_start = 0;
    int zone_end = 0;
};

void read_info(Reader& r) {
    const std::int64_t end = r.list("INFO");
    while (r.pos() < end) {
        const auto [id, size] = r.sub_chunk(end);
        if (id != "ifil" && id != "iver" && id != "isng" && id != "INAM" &&
            id != "irom" && id != "ICRD" && id != "IENG" && id != "IPRD" &&
            id != "ICOP" && id != "ICMT" && id != "ISFT") {
            fail("the INFO list contains an unknown ID");
        }
        // Nothing of INFO is kept: each sub-chunk is skipped by its size.
        r.skip(size);
    }
}

std::vector<std::int16_t> read_samples(Reader& r) {
    const std::int64_t end = r.list("sdta");
    std::vector<std::int16_t> samples;
    bool found = false;
    while (r.pos() < end) {
        const auto [id, size] = r.sub_chunk(end);
        if (id == "smpl") {
            const int count = size / 2;
            const auto bytes = static_cast<std::size_t>(count) * 2;
            const std::uint8_t* at = r.take(static_cast<std::int64_t>(bytes));
            samples.assign(static_cast<std::size_t>(count), 0);
            std::memcpy(samples.data(), at, bytes);
            // An odd size's last byte is no sample.
            r.skip(size - static_cast<std::int32_t>(bytes));
            found = true;
            continue;
        }
        if (id == "sm24") {
            // 24-bit audio is not supported.
            r.skip(size);
            continue;
        }
        fail("the sdta list contains an unknown ID");
    }

    if (!found) {
        fail("no valid sample data was found");
    }
    if (samples.size() < 2) {
        fail("the sample data is too short");
    }
    if (std::memcmp(samples.data(), "OggS", 4) == 0) {
        fail("SoundFont3 is not supported");
    }
    return samples;
}

std::vector<PresetInfo> read_presets(Reader& r, int size) {
    const int count = record_count(size, preset_record, "preset");
    std::vector<PresetInfo> infos(static_cast<std::size_t>(count));
    for (PresetInfo& p : infos) {
        r.skip(sample_name);
        p.patch = r.u16();
        p.bank = r.u16();
        p.zone_start = r.u16();
        r.skip(12);  // library, genre, morphology
    }
    for (int i = 0; i + 1 < count; ++i) {
        infos[i].zone_end = infos[i + 1].zone_start - 1;
    }
    return infos;
}

std::vector<InstrumentInfo> read_instruments(Reader& r, int size) {
    const int count = record_count(size, instrument_record, "instrument");
    std::vector<InstrumentInfo> infos(static_cast<std::size_t>(count));
    for (InstrumentInfo& p : infos) {
        r.skip(sample_name);
        p.zone_start = r.u16();
    }
    for (int i = 0; i + 1 < count; ++i) {
        infos[i].zone_end = infos[i + 1].zone_start - 1;
    }
    return infos;
}

std::vector<ZoneInfo> read_bag(Reader& r, int size) {
    const int count = record_count(size, bag_record, "zone");
    std::vector<ZoneInfo> zones(static_cast<std::size_t>(count));
    for (ZoneInfo& z : zones) {
        z.generator_index = r.u16();
        r.skip(2);  // modulator index
    }
    for (int i = 0; i + 1 < count; ++i) {
        zones[i].generator_count =
            zones[i + 1].generator_index - zones[i].generator_index;
    }
    return zones;
}

std::vector<Generator> read_generators(Reader& r, int size) {
    // The last one is the terminator.
    const int count = record_count(size, generator_record, "generator") - 1;
    if (count < 0) {
        fail("the generator list is invalid");
    }
    std::vector<Generator> gens(static_cast<std::size_t>(count));
    for (Generator& g : gens) {
        g.type = r.u16();
        g.value = r.u16();
    }
    r.skip(generator_record);
    return gens;
}

SampleHeader read_sample(Reader& r) {
    SampleHeader s;
    r.skip(sample_name);
    s.start = r.i32();
    s.end = r.i32();
    s.start_loop = r.i32();
    s.end_loop = r.i32();
    s.sample_rate = r.i32();
    s.original_pitch = r.u8();
    s.pitch_correction = r.i8();
    r.skip(4);  // link, type
    return s;
}

std::vector<SampleHeader> read_sample_headers(Reader& r, int size) {
    // The last one is the terminator.
    const int count = record_count(size, sample_record, "sample header") - 1;
    if (count < 0) {
        fail("the sample header list is invalid");
    }
    std::vector<SampleHeader> headers(static_cast<std::size_t>(count));
    for (SampleHeader& s : headers) {
        s = read_sample(r);
    }
    read_sample(r);
    return headers;
}

void discard_modulators(Reader& r, int size) {
    // Only skipped, so not capped.
    if (size % modulator_record != 0) {
        fail("the modulator list is invalid");
    }
    r.skip(size);
}

std::vector<Zone> make_zones(const std::vector<ZoneInfo>& infos,
                             const std::vector<Generator>& gens) {
    if (infos.size() <= 1) {
        fail("no valid zone was found");
    }
    // The last one is the terminator.
    std::vector<Zone> zones(infos.size() - 1);
    for (std::size_t i = 0; i < zones.size(); ++i) {
        const ZoneInfo& info = infos[i];
        const std::int64_t last =
            static_cast<std::int64_t>(info.generator_index) +
            info.generator_count;
        if (info.generator_count < 0 ||
            last > static_cast<std::int64_t>(gens.size())) {
            fail("a zone's generators are out of range");
        }
        zones[i] = Zone{gens.data() + info.generator_index,
                        info.generator_count};
    }
    return zones;
}

/// The zones [start, start + count) of `zones`; throws when out of range.
const Zone* zone_span(const std::vector<Zone>& zones, int start, int count) {
    if (count <= 0) {
        fail("an instrument or preset has no zone");
    }
    if (static_cast<std::int64_t>(start) + count >
        static_cast<std::int64_t>(zones.size())) {
        fail("an instrument or preset's zones are out of range");
    }
    return zones.data() + start;
}

/// Whether the first zone is the global one (it does not end on `link`).
bool global_first(const Zone& z, Gen link) {
    return z.count == 0 ||
           z.first[z.count - 1].type != static_cast<std::uint16_t>(link);
}

Generators apply(Generators gs, const Zone* global, const Zone& local) {
    if (global != nullptr) {
        for (int i = 0; i < global->count; ++i) {
            gs.apply(global->first[i].type, global->first[i].value);
        }
    }
    for (int i = 0; i < local.count; ++i) {
        gs.apply(local.first[i].type, local.first[i].value);
    }
    return gs;
}

std::vector<InstrumentRegion> instrument_regions(
    const Zone* zones, int count, const std::vector<SampleHeader>& samples) {
    const bool has_global = global_first(zones[0], Gen::SampleId);
    const Zone* global = has_global ? &zones[0] : nullptr;
    const int first = has_global ? 1 : 0;

    std::vector<InstrumentRegion> regions;
    regions.reserve(static_cast<std::size_t>(count - first));
    for (int i = first; i < count; ++i) {
        const Generators gs =
            apply(InstrumentRegion::defaults(), global, zones[i]);
        const int id = gs[Gen::SampleId];
        if (id < 0 || id >= static_cast<int>(samples.size())) {
            fail("an instrument contains an invalid sample ID");
        }
        regions.emplace_back(gs, samples[static_cast<std::size_t>(id)]);
    }
    return regions;
}

std::vector<PresetRegion> preset_regions(
    const Zone* zones, int count, const std::vector<Instrument>& instruments) {
    const bool has_global = global_first(zones[0], Gen::Instrument);
    const Zone* global = has_global ? &zones[0] : nullptr;
    const int first = has_global ? 1 : 0;

    std::vector<PresetRegion> regions;
    regions.reserve(static_cast<std::size_t>(count - first));
    for (int i = first; i < count; ++i) {
        const Generators gs = apply(PresetRegion::defaults(), global, zones[i]);
        const int id = gs[Gen::Instrument];
        if (id < 0 || id >= static_cast<int>(instruments.size())) {
            fail("a preset contains an invalid instrument ID");
        }
        regions.emplace_back(gs, instruments[static_cast<std::size_t>(id)]);
    }
    return regions;
}

}  // namespace

void Generators::apply(std::uint16_t type, std::uint16_t value) {
    // Unknown generators are ignored.
    if (type >= gen_count) {
        return;
    }
    gs_[type] = static_cast<std::int16_t>(value);
}

bool Generators::contains(int key, int velocity) const {
    const int keys = (*this)[Gen::KeyRange];
    const int velocities = (*this)[Gen::VelocityRange];
    const bool in_keys = (keys & 0xFF) <= key && key <= ((keys >> 8) & 0xFF);
    const bool in_velocities = (velocities & 0xFF) <= velocity &&
                               velocity <= ((velocities >> 8) & 0xFF);
    return in_keys && in_velocities;
}

Generators InstrumentRegion::defaults() {
    Generators gs;
    gs.set(Gen::InitialFilterCutoffFrequency, default_cutoff);
    for (Gen g : {Gen::DelayModulationLfo, Gen::DelayVibratoLfo,
                  Gen::DelayModulationEnvelope, Gen::AttackModulationEnvelope,
                  Gen::HoldModulationEnvelope, Gen::DecayModulationEnvelope,
                  Gen::ReleaseModulationEnvelope, Gen::DelayVolumeEnvelope,
                  Gen::AttackVolumeEnvelope, Gen::HoldVolumeEnvelope,
                  Gen::DecayVolumeEnvelope, Gen::ReleaseVolumeEnvelope}) {
        gs.set(g, instant);
    }
    gs.set(Gen::KeyRange, full_range);
    gs.set(Gen::VelocityRange, full_range);
    gs.set(Gen::KeyNumber, unset);
    gs.set(Gen::Velocity, unset);
    gs.set(Gen::ScaleTuning, default_scale_tuning);
    gs.set(Gen::OverridingRootKey, unset);
    return gs;
}

int InstrumentRegion::offset(Gen coarse, Gen fine) const {
    return coarse_unit * gs_[coarse] + gs_[fine];
}

int InstrumentRegion::sample_start() const {
    return add_wrap(sample_->start, offset(Gen::StartAddressCoarseOffset,
                                           Gen::StartAddressOffset));
}

int InstrumentRegion::sample_end() const {
    return add_wrap(sample_->end,
                    offset(Gen::EndAddressCoarseOffset, Gen::EndAddressOffset));
}

int InstrumentRegion::sample_start_loop() const {
    return add_wrap(sample_->start_loop,
                    offset(Gen::StartLoopAddressCoarseOffset,
                           Gen::StartLoopAddressOffset));
}

int InstrumentRegion::sample_end_loop() const {
    return add_wrap(sample_->end_loop, offset(Gen::EndLoopAddressCoarseOffset,
                                              Gen::EndLoopAddressOffset));
}

LoopMode InstrumentRegion::loop_mode() const {
    const int mode = sample_modes();
    return mode != 2 ? static_cast<LoopMode>(mode) : LoopMode::NoLoop;
}

int InstrumentRegion::root_key() const {
    const int key = gs_[Gen::OverridingRootKey];
    return key != unset ? key : sample_->original_pitch;
}

Generators PresetRegion::defaults() {
    Generators gs;
    gs.set(Gen::KeyRange, full_range);
    gs.set(Gen::VelocityRange, full_range);
    return gs;
}

float RegionPair::seconds(Gen g) const {
    return timecents_to_seconds(static_cast<float>(sum(g)));
}

float RegionPair::hertz(Gen g) const {
    return cents_to_hertz(static_cast<float>(sum(g)));
}

float RegionPair::tenth_in(Gen g, int lo, int hi) const {
    const int v = std::min(std::max(sum(g), lo), hi);
    return 0.1f * static_cast<float>(v);
}

int RegionPair::fine_tune() const {
    return sum(Gen::FineTune) + instrument_->sample().pitch_correction;
}

SoundFont::SoundFont(const std::uint8_t* data, std::size_t size) {
    Reader r(data, size);
    if (!r.four_cc("RIFF")) {
        fail("the RIFF chunk was not found");
    }
    r.i32();
    if (!r.four_cc("sfbk")) {
        fail("the RIFF chunk is not 'sfbk'");
    }

    read_info(r);
    wave_ = read_samples(r);

    const std::int64_t end = r.list("pdta");
    std::vector<PresetInfo> preset_infos;
    std::vector<ZoneInfo> preset_bag;
    std::vector<Generator> preset_gens;
    std::vector<InstrumentInfo> instrument_infos;
    std::vector<ZoneInfo> instrument_bag;
    std::vector<Generator> instrument_gens;
    // Which of the seven sub-chunks were found (an empty one counts).
    enum Seen { Phdr = 1, Pbag = 2, Pgen = 4, Inst = 8, Ibag = 16, Igen = 32,
                Shdr = 64, All = 127 };
    int seen = 0;
    while (r.pos() < end) {
        const auto [id, chunk] = r.sub_chunk(end);
        const std::int64_t start = r.pos();
        if (id == "phdr") {
            preset_infos = read_presets(r, chunk);
            seen |= Phdr;
        } else if (id == "pbag") {
            preset_bag = read_bag(r, chunk);
            seen |= Pbag;
        } else if (id == "pmod" || id == "imod") {
            discard_modulators(r, chunk);
        } else if (id == "pgen") {
            preset_gens = read_generators(r, chunk);
            seen |= Pgen;
        } else if (id == "inst") {
            instrument_infos = read_instruments(r, chunk);
            seen |= Inst;
        } else if (id == "ibag") {
            instrument_bag = read_bag(r, chunk);
            seen |= Ibag;
        } else if (id == "igen") {
            instrument_gens = read_generators(r, chunk);
            seen |= Igen;
        } else if (id == "shdr") {
            samples_ = read_sample_headers(r, chunk);
            seen |= Shdr;
        } else {
            fail("the pdta list contains an unknown ID");
        }
        r.ended(start, chunk);
    }
    if (seen != All) {
        fail("a pdta sub-chunk was not found");
    }

    const std::vector<Zone> instrument_zones =
        make_zones(instrument_bag, instrument_gens);
    if (instrument_infos.size() <= 1) {
        fail("no valid instrument was found");
    }
    // The last one is the terminator.
    instruments_.reserve(instrument_infos.size() - 1);
    for (std::size_t i = 0; i + 1 < instrument_infos.size(); ++i) {
        const InstrumentInfo& info = instrument_infos[i];
        const int count = info.zone_end - info.zone_start + 1;
        const Zone* zones = zone_span(instrument_zones, info.zone_start, count);
        instruments_.emplace_back(instrument_regions(zones, count, samples_));
    }

    const std::vector<Zone> preset_zones = make_zones(preset_bag, preset_gens);
    if (preset_infos.size() <= 1) {
        fail("no valid preset was found");
    }
    presets_.reserve(preset_infos.size() - 1);
    for (std::size_t i = 0; i + 1 < preset_infos.size(); ++i) {
        const PresetInfo& info = preset_infos[i];
        const int count = info.zone_end - info.zone_start + 1;
        const Zone* zones = zone_span(preset_zones, info.zone_start, count);
        presets_.emplace_back(info.patch, info.bank,
                              preset_regions(zones, count, instruments_));
    }

    check_pairs();
    check_samples();
    check_regions();
}

void SoundFont::check_pairs() const {
    // A note-on walks its preset's pairs: beyond the cap one note would
    // stall the music thread (65535 x 65535 fit in a small file).
    for (const Preset& p : presets_) {
        std::int64_t pairs = 0;
        for (const PresetRegion& r : p.regions()) {
            pairs += static_cast<std::int64_t>(r.instrument().regions().size());
        }
        if (pairs > max_preset_pairs) {
            fail("a preset has too many regions");
        }
    }
}

void SoundFont::check_samples() const {
    // The guard makes a read past a sample's end safe.
    const std::int64_t count =
        static_cast<std::int64_t>(wave_.size()) - sample_guard;
    for (const SampleHeader& s : samples_) {
        if (!(0 <= s.start && s.start < count) ||
            !(0 <= s.start_loop && s.start_loop < count) ||
            !(0 < s.end && s.end <= count) ||
            !(0 <= s.end_loop && s.end_loop <= count)) {
            fail("a sample is out of range");
        }
        if (s.sample_rate <= 0) {
            fail("a sample has no sample rate");
        }
    }
}

void SoundFont::check_regions() const {
    const std::int64_t count =
        static_cast<std::int64_t>(wave_.size()) - sample_guard;
    for (const Instrument& instrument : instruments_) {
        for (const InstrumentRegion& r : instrument.regions()) {
            const int start = r.sample_start();
            const int start_loop = r.sample_start_loop();
            const int end = r.sample_end();
            const int end_loop = r.sample_end_loop();
            if (!(0 <= start && start < count) ||
                !(0 <= start_loop && start_loop < count) ||
                !(0 < end && end <= count) ||
                !(0 <= end_loop && end_loop <= count)) {
                fail("an instrument's sample is out of range");
            }

            switch (r.sample_modes()) {
                case static_cast<int>(LoopMode::NoLoop):
                case static_cast<int>(LoopMode::Continuous):
                case 2:
                case static_cast<int>(LoopMode::LoopUntilNoteOff):
                    break;
                default:
                    fail("an instrument has an invalid loop mode");
            }
        }
    }
}

}  // namespace skynet::audio::meltysynth
