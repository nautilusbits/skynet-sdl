// Port of SkyNet.Game/Audio/MovieCues.cs.

#include "audio/movie_cues.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

#include "formats/vid_file.h"
#include "audio/sound_bank.h"

namespace skynet::audio {

namespace {

// A cue's volume at full scale (DOS scales it by the effects volume, the
// port by the bus).
constexpr float max_volume = 127.0f;

struct Cue {
    int frame;
    int sound;
    int volume;
};

struct Cues {
    std::string_view movie;
    std::vector<std::string_view> names;
    std::vector<Cue> list;
};

const std::array<Cues, 2>& table() {
    static const std::array<Cues, 2> cues{{
        {"BEGIN",
         {"BAMSTRET.RAW", "BNUKE.RAW", "LFWGRV.RAW", "RFWGRV.RAW", "BHK.RAW",
          "LASER1.RAW", "EXPLO1.RAW", "TURRET.RAW", "BDTHCAMP.RAW",
          "GRUNT1.RAW", "CARCOLL1.RAW", "HVYFT5.RAW", "HYDRA2.RAW",
          "BAMFIRE.RAW", "BEXPLO2.RAW"},
         {{1, 0, 127},    {66, 1, 127},   {102, 4, 100},  {102, 13, 127},
          {185, 8, 127},  {309, 6, 127},  {334, 5, 100},  {336, 5, 100},
          {336, 2, 127},  {339, 5, 100},  {339, 3, 120},  {343, 2, 110},
          {347, 3, 100},  {348, 5, 100},  {351, 2, 90},   {352, 5, 100},
          {353, 5, 100},  {355, 3, 80},   {357, 5, 100},  {358, 2, 80},
          {361, 5, 100},  {362, 3, 90},   {366, 2, 100},  {367, 5, 100},
          {369, 5, 100},  {370, 3, 110},  {374, 2, 120},  {375, 3, 32},
          {375, 5, 100},  {377, 5, 100},  {379, 5, 100},  {379, 2, 32},
          {380, 3, 90},   {380, 5, 100},  {384, 5, 100},  {384, 2, 80},
          {386, 5, 100},  {388, 3, 70},   {388, 5, 100},  {392, 2, 60},
          {393, 5, 100},  {397, 3, 100},  {407, 2, 100},  {417, 3, 100},
          {427, 2, 100},  {435, 3, 100},  {443, 2, 100},  {454, 3, 100},
          {456, 12, 127}, {457, 5, 100},  {461, 2, 100},  {461, 11, 127},
          {461, 12, 100}, {462, 5, 100},  {466, 11, 100}, {467, 12, 127},
          {470, 3, 100},  {470, 5, 100},  {472, 11, 127}, {473, 12, 100},
          {478, 5, 100},  {478, 11, 100}, {479, 2, 100},  {479, 12, 127},
          {483, 12, 100}, {484, 11, 127}, {487, 5, 100},  {488, 11, 100},
          {489, 3, 50},   {490, 12, 127}, {495, 11, 127}, {495, 12, 100},
          {496, 5, 100},  {499, 2, 50},   {500, 11, 100}, {501, 7, 100},
          {507, 5, 100},  {511, 9, 100},  {513, 5, 100},  {525, 14, 127},
          {533, 10, 100}, {536, 10, 100}, {539, 10, 100}, {544, 10, 100}}},
        {"END",
         {"AMB_CORE.RAW", "DOORB.RAW", "LFWMET.RAW", "RFWMET.RAW",
          "TERMITOR.RAW", "LASER1.RAW", "EXPLO1.RAW", "EXPLO2.RAW",
          "GAUSS1.RAW", "GRUNT1.RAW", "PIPEHIT1.RAW", "BREATHIN.RAW",
          "SOFTTERM.RAW", "TURRET.RAW", "AMB_FIRE.RAW", "RUSHWIND.RAW",
          "AMB_WIND.RAW", "MOVGTERM.RAW", "GAUSS1.RAW", "AMB_CITY.RAW"},
         {{1, 0, 80},     {27, 1, 127},   {36, 2, 32},    {42, 3, 36},
          {46, 2, 40},    {51, 3, 44},    {56, 2, 48},    {61, 3, 44},
          {66, 2, 40},    {68, 1, 48},    {71, 3, 36},    {75, 2, 32},
          {76, 1, 127},   {84, 4, 100},   {93, 5, 100},   {96, 5, 100},
          {98, 5, 100},   {101, 5, 100},  {104, 5, 100},  {107, 5, 100},
          {109, 5, 100},  {111, 5, 100},  {111, 6, 127},  {116, 5, 100},
          {117, 5, 100},  {121, 5, 100},  {126, 5, 100},  {127, 8, 127},
          {127, 5, 100},  {132, 5, 100},  {136, 5, 100},  {137, 5, 100},
          {137, 12, 48},  {140, 9, 64},   {142, 2, 64},   {147, 10, 64},
          {148, 3, 64},   {153, 10, 64},  {153, 4, 16},   {161, 9, 64},
          {179, 11, 96},  {179, 17, 64},  {208, 13, 64},  {223, 18, 127},
          {234, 14, 90},  {257, 15, 127}, {301, 19, 127}, {330, 19, 80},
          {349, 16, 100}, {399, 16, 100}}},
    }};
    return cues;
}

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::toupper(static_cast<unsigned char>(x)) ==
                      std::toupper(static_cast<unsigned char>(y));
           });
}

// Adds a clip at start, resampled to the track's rate by the nearest sample
// (the clips are 11025 Hz).
void mix(std::vector<float>& track, int start,
         const retroeng::audio::Sound& clip, float volume) {
    const double step = clip.sample_rate() /
                        static_cast<double>(SoundBank::raw_rate);
    const int size = static_cast<int>(track.size());
    for (int i = std::max(start, 0); i < size; ++i) {
        const int at = static_cast<int>((i - start) * step);
        if (at >= clip.frames()) {
            return;
        }
        track[static_cast<std::size_t>(i)] +=
            clip.samples()[static_cast<std::size_t>(at)] * volume;
    }
}

}  // namespace

std::optional<retroeng::audio::Sound> MovieCues::soundtrack(
    std::string_view movie, const formats::VidFile& vid, const Clip& sound) {
    const auto& all = table();
    const auto found =
        std::find_if(all.begin(), all.end(), [movie](const Cues& c) {
            return same_name(c.movie, movie);
        });
    if (found == all.end()) {
        return std::nullopt;
    }

    std::vector<float> track(static_cast<std::size_t>(
        vid.seconds() * SoundBank::raw_rate));
    for (const Cue& cue : found->list) {
        const std::shared_ptr<const retroeng::audio::Sound> clip =
            sound(std::string(found->names[static_cast<std::size_t>(cue.sound)]));
        if (!clip || clip->channels() != 1) {
            continue;
        }

        // Frame n fires once n frames are decoded: when frame n - 1 (from 0)
        // shows.
        const int start = static_cast<int>(vid.frame_time(cue.frame - 1) *
                                           SoundBank::raw_rate);
        mix(track, start, *clip, static_cast<float>(cue.volume) / max_volume);
    }

    // Voices add up as in DOS's mixer, clipped at full scale.
    for (float& v : track) {
        v = std::clamp(v, -1.0f, 1.0f);
    }

    return retroeng::audio::Sound(std::move(track), 1, SoundBank::raw_rate,
                                  retroeng::audio::Looping::Once);
}

}  // namespace skynet::audio
